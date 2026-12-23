// Ports the canonical release (NTSC-U RIPEAF, projects/opua) to another release of the same game, e.g. NTSC-J RIPJAF
// (projects/opua-jp). Every release is the same game built from (almost) the same sources, so most functions are
// byte-identical once the address-bearing fields are masked. The runtime names guest addresses by their canonical
// (NTSC-U) address (runtime/include/guest_abi/guest_region.h); this tool writes the release's address map, which the
// translator applies to the runtime's registrations and emits into generated/RuntimeConfig.h for MKW_GADDR.
//
// Matching (the method of the UC1 -> UC2 port, tools/uc1-uc2-match.mjs in the Unlimited Cruise 2 recompilation, made per release):
//   1. masked hash: mask b/bl targets, lis immediates and the low halves paired with them (addi/ori/loads/stores off
//      a lis register, r13 or r2); functions whose masked bytes are unique in both DOLs pair up (exact); groups of
//      identical functions in the same order pair in order (exact-ordered),
//   2. SDK names: a function named by a unique Dolphin signature in the release (dsy_matches.txt) pairs with the canonical
//      function of the same name in projects/opua/MAP.txt (name; the release may link another SDK build),
//   3. call graph: a bl at the same instruction index of two paired functions of equal length pairs the callees (call),
//   4. data: every address-bearing instruction of a paired equal-length function votes canonical -> release for the address
//      it forms (r13/r2 + simm, lis hi + lo); a data address maps when its votes are unanimous, or when it lies between
//      two unanimous neighbours that moved by the same delta (bracketed).
// A canonical code address maps to the partner start (function start) or to the same offset in an equal-length
// partner (inside); anything else is left out and listed in the report.
//
// usage: node tools/release-port.mjs --release opua-jp [--canonical opua] [--query a,b,...]
// Reads   projects/<canonical>/{recomp.yml,ghidra_functions.txt,MAP.txt,map_config.json,sdk_names.tsv,native_entries.tsv}
//         projects/<release>/{recomp.yml,ghidra_functions.txt,dsy_matches.txt}, both main.dol (recomp.yml inputs.dol)
//         and runtime/ (every canonical address the runtime names).
// Writes  projects/<release>/address_map.tsv        canonical<TAB>release<TAB>kind<TAB>evidence (only certain rows)
//         projects/<release>/address_map_report.md  runtime addresses without a certain counterpart, per file
//         projects/<release>/sdk_names.tsv          the canonical manual SDK names, ported through the pairing
//         projects/<release>/native_entries.tsv     the canonical native slots/thunks, ported
//         build/release-port/<release>/release_pairs.json  the full pairing (functions, data votes); developer-only
// Rows are evidence from byte matching; anything a native depends on still has to boot and run on the release.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const argv = process.argv.slice(2);
const opt = k => { const i = argv.indexOf(k); return i >= 0 ? argv[i + 1] : undefined; };
const canonicalId = opt('--canonical') ?? 'opua';
const releaseId = opt('--release');
if (!releaseId) { console.error('usage: node tools/release-port.mjs --release <project id> [--canonical opua]'); process.exit(2); }
const pdir = id => path.join(root, 'projects', id);
const hx = v => (v >>> 0).toString(16).toUpperCase().padStart(8, '0');

// ---- project manifests -------------------------------------------------------------------------------------------
function readProject(id) {
  const yml = fs.readFileSync(path.join(pdir(id), 'recomp.yml'), 'utf8');
  const get = re => { const m = yml.match(re); if (!m) throw new Error(`projects/${id}/recomp.yml: ${re} not found`); return m[1]; };
  const workspace = path.resolve(pdir(id), get(/^workspace_root:\s*(\S+)/m));
  return {
    id, gameId: get(/^\s+game_id:\s*(\S+)/m),
    dol: path.resolve(workspace, get(/^\s+path:\s*(\S+main\.dol)\s*$/m)),
    sda: { 13: parseInt(get(/^\s+sda_base:\s*0x([0-9A-Fa-f]+)/m), 16), 2: parseInt(get(/^\s+sda2_base:\s*0x([0-9A-Fa-f]+)/m), 16) },
  };
}
const P = readProject(canonicalId), R = readProject(releaseId);

// ---- DOL and functions -------------------------------------------------------------------------------------------
function loadDol(file) {
  const b = fs.readFileSync(file);
  const secs = [];
  for (let i = 0; i < 18; i++) {
    const off = b.readUInt32BE(i * 4), addr = b.readUInt32BE(0x48 + i * 4), size = b.readUInt32BE(0x90 + i * 4);
    if (size) secs.push({ i, off, addr, size, text: i < 7 });
  }
  const bss = { addr: b.readUInt32BE(0xD8), size: b.readUInt32BE(0xDC) };
  const read = a => { for (const s of secs) if (a >= s.addr && a + 4 <= s.addr + s.size) return b.readUInt32BE(s.off + a - s.addr); return null; };
  const isText = a => secs.some(s => s.text && a >= s.addr && a < s.addr + s.size);
  return { read, isText, secs, bss, end: bss.addr + bss.size };
}
function loadFuncs(file, dol) {
  const starts = [...new Set(fs.readFileSync(file, 'utf8').split(/\r?\n/).map(l => l.trim().split(/\s+/)[0]).filter(Boolean)
    .map(a => parseInt(a, 16)).filter(a => dol.isText(a)))].sort((x, y) => x - y);
  const funcs = [];
  for (let i = 0; i < starts.length; i++) {
    const s = starts[i];
    let e = i + 1 < starts.length ? starts[i + 1] : s + 4;
    const sec = dol.secs.find(x => x.text && s >= x.addr && s < x.addr + x.size); if (e > sec.addr + sec.size) e = sec.addr + sec.size;
    const words = []; for (let a = s; a < e; a += 4) words.push(dol.read(a) >>> 0);
    while (words.length > 1 && words[words.length - 1] === 0) words.pop(); // alignment padding
    funcs.push({ s, words });
  }
  return funcs;
}
const sx = v => (v & 0x8000 ? v - 0x10000 : v);
function analyse(f) {
  const lisVal = new Map(); const masked = []; const calls = []; const refs = [];
  f.words.forEach((w, i) => {
    const op = w >>> 26, rD = (w >>> 21) & 31, rA = (w >>> 16) & 31, imm = w & 0xffff;
    let m = w, ref = null;
    if (op === 18) {
      const li = (w & 0x03fffffc) << 6 >> 6; const aa = w & 2;
      calls[i] = ((aa ? 0 : f.s + i * 4) + li) >>> 0; m = w & 0xfc000003;
    } else if (op === 15) {
      if (rA === 0) lisVal.set(rD, imm << 16); else lisVal.delete(rD);
      m = w & 0xffff0000;
    } else {
      const memOp = (op >= 32 && op <= 55) || op === 56 || op === 57 || op === 60 || op === 61;
      const immOp = op === 14 || op === 24 || memOp;
      if (immOp && (rA === 13 || rA === 2 || (op !== 24 && rA !== 0 && lisVal.has(rA)) || (op === 24 && lisVal.has(rD === rA ? rA : (w >>> 21) & 31)))) {
        if (op === 24) { const rs = (w >>> 21) & 31; if (lisVal.has(rs)) ref = (lisVal.get(rs) | imm) >>> 0; }
        else if (rA === 13 || rA === 2) ref = { base: rA, off: sx(imm) };
        else ref = (lisVal.get(rA) + sx(imm)) >>> 0;
        m = memOp && (op === 56 || op === 57 || op === 60 || op === 61) ? w & 0xfffff000 : w & 0xffff0000;
      }
      const writesRD = (op >= 32 && op <= 35) || (op >= 40 && op <= 43) || op === 46 || op === 14 || op === 31 || op === 21 || op === 20 || op === 28 || op === 29 || op === 7 || op === 8 || op === 12 || op === 13;
      if (op === 24 || op === 25 || op === 28 || op === 29 || op === 26 || op === 27) lisVal.delete(rA);
      else if (writesRD) lisVal.delete(rD);
      if (op === 31) lisVal.delete(rA);
      if (op === 18 && (w & 1)) lisVal.clear();
    }
    if (op === 16 && (w & 1)) lisVal.clear();
    masked.push(m >>> 0); refs[i] = ref;
  });
  f.masked = masked; f.calls = calls; f.refs = refs;
  f.hash = masked.length + ':' + Buffer.from(Uint32Array.from(masked).buffer).toString('base64');
}

const dolP = loadDol(P.dol), dolR = loadDol(R.dol);
const fP = loadFuncs(path.join(pdir(canonicalId), 'ghidra_functions.txt'), dolP);
const fR = loadFuncs(path.join(pdir(releaseId), 'ghidra_functions.txt'), dolR);
fP.forEach(analyse); fR.forEach(analyse);
const byP = new Map(fP.map(f => [f.s, f])), byR = new Map(fR.map(f => [f.s, f]));
const group = fs_ => { const m = new Map(); for (const f of fs_) { const a = m.get(f.hash); a ? a.push(f) : m.set(f.hash, [f]); } return m; };
const gP = group(fP), gR = group(fR);

const pair = new Map(); const rpair = new Map(); const how = new Map();
const link = (a, b, h) => { if (pair.has(a.s) || rpair.has(b.s)) return false; pair.set(a.s, b.s); rpair.set(b.s, a.s); how.set(a.s, h); return true; };
for (const [h, a] of gP) { const b = gR.get(h); if (a.length === 1 && b?.length === 1 && a[0].words.length > 2) link(a[0], b[0], 'exact'); }
for (const [h, a] of gP) { const b = gR.get(h); if (b && a.length === b.length && a.length > 1 && a[0].words.length > 4) a.forEach((x, i) => link(x, b[i], 'exact-ordered')); }

// SDK names: canonical MAP.txt names vs the release's unique Dolphin signature names.
const palNames = new Map(); // name -> [addr]
for (const line of fs.readFileSync(path.join(pdir(canonicalId), 'MAP.txt'), 'utf8').split(/\r?\n/)) {
  const m = line.match(/^([0-9a-fA-F]{8}) ([A-Za-z_][A-Za-z0-9_]*)$/); if (!m || /^(addr|FUN_|LAB_|thunk_)/.test(m[2])) continue;
  const a = parseInt(m[1], 16); (palNames.get(m[2]) ?? palNames.set(m[2], []).get(m[2])).push(a);
}
const relNames = new Map();
for (const line of fs.readFileSync(path.join(pdir(releaseId), 'dsy_matches.txt'), 'utf8').split(/\r?\n/)) {
  // "ADDR Name<TAB>lib.a Obj.o ; ghidra=..."; ambiguous matches list alternatives with '|' and are skipped
  const m = line.match(/^([0-9a-fA-F]{8}) ([A-Za-z_][A-Za-z0-9_]*)(?:\s|;|$)/); if (!m || line.split(';')[0].includes('|') || line.includes('(entry of')) continue;
  const a = parseInt(m[1], 16); (relNames.get(m[2]) ?? relNames.set(m[2], []).get(m[2])).push(a);
}
let named = 0;
for (const [name, ra] of relNames) {
  const pa = palNames.get(name); if (!pa || pa.length !== 1 || ra.length !== 1) continue;
  const a = byP.get(pa[0]), b = byR.get(ra[0]); if (a && b && link(a, b, 'name:' + name)) named++;
}
// Call-graph propagation.
const propagate = () => {
  for (let changed = true; changed;) {
    changed = false;
    for (const [s1, s2] of [...pair]) {
      const a = byP.get(s1), b = byR.get(s2); if (a.words.length !== b.words.length) continue;
      a.calls.forEach((t1, i) => {
        const t2 = b.calls[i]; if (t1 === undefined || t2 === undefined) return;
        const c1 = byP.get(t1), c2 = byR.get(t2); if (!c1 || !c2) return;
        if (!pair.has(t1) && !rpair.has(t2) && (c1.hash === c2.hash || Math.abs(c1.words.length - c2.words.length) <= 2)) changed = link(c1, c2, 'call') || changed;
      });
    }
  }
};
propagate();
// Call sequences: two paired functions that differ in length (another SDK build, a changed game function) still make
// their calls in the same order when they make the same number of calls. Every such pair votes callee -> callee; an
// unpaired function pairs when all its votes agree and its partner is unpaired too. Repeated with the propagation
// above until nothing changes.
for (let round = 0; round < 8; round++) {
  const cv = new Map(); // pal callee -> Map(release callee -> votes)
  for (const [s1, s2] of pair) {
    const a = byP.get(s1), b = byR.get(s2);
    const ca = a.calls.filter(t => t !== undefined && byP.has(t)), cb = b.calls.filter(t => t !== undefined && byR.has(t));
    if (ca.length !== cb.length || ca.length === 0) continue;
    // the paired callees must line up, or the sequences are not the same calls
    if (ca.some((t, i) => pair.has(t) && pair.get(t) !== cb[i])) continue;
    ca.forEach((t, i) => {
      if (pair.has(t) || rpair.has(cb[i])) return;
      let v = cv.get(t); if (!v) cv.set(t, v = new Map()); v.set(cb[i], (v.get(cb[i]) ?? 0) + 1);
    });
  }
  let added = 0;
  for (const [t, v] of cv) {
    if (v.size !== 1) continue;
    const [[u]] = [...v];
    if (link(byP.get(t), byR.get(u), 'call-seq')) added++;
  }
  if (!added) break;
  propagate();
}

// Data votes.
const ea = (r, sda) => (typeof r === 'number' ? r : (sda[r.base] + r.off) >>> 0);
const votes = new Map();
for (const [s1, s2] of pair) {
  const a = byP.get(s1), b = byR.get(s2); if (a.words.length !== b.words.length) continue;
  a.refs.forEach((r1, i) => {
    const r2 = b.refs[i]; if (!r1 || !r2) return;
    const x = ea(r1, P.sda), y = ea(r2, R.sda);
    let v = votes.get(x); if (!v) votes.set(x, v = new Map()); v.set(y, (v.get(y) ?? 0) + 1);
  });
}
const dataMap = new Map();
for (const [x, v] of votes) {
  const best = [...v].sort((p, q) => q[1] - p[1]); const tot = best.reduce((n, e) => n + e[1], 0);
  dataMap.set(x, { to: best[0][0], n: best[0][1], of: tot, alt: best.slice(1, 3) });
}
// Link order: both DOLs are linked from the same objects in the same order. Between two consecutive paired functions
// (P_a -> R_a, P_b -> R_b with R_a < R_b), when the canonical and the release side hold the same number of unpaired
// functions, they pair in order if each pair is close in size (within a quarter, or 8 instructions) and makes about
// the same number of calls. Runs with the call-sequence pass until neither adds a pair.
const blCount = f => f.calls.filter(t => t !== undefined).length;
const gapPass = () => {
  const order = [...pair].sort((p, q) => p[0] - q[0]);
  const idxP = new Map(fP.map((f, i) => [f.s, i])), idxR = new Map(fR.map((f, i) => [f.s, i]));
  let added = 0;
  for (let k = 0; k + 1 < order.length; k++) {
    const [pa, ra] = order[k], [pb, rb] = order[k + 1];
    if (rb <= ra) continue;
    const gp = fP.slice(idxP.get(pa) + 1, idxP.get(pb)), gr = fR.slice(idxR.get(ra) + 1, idxR.get(rb));
    if (gp.length === 0 || gp.length !== gr.length || gp.length > 16) continue;
    if (gp.some(f => pair.has(f.s)) || gr.some(g => rpair.has(g.s))) continue;
    const fits = gp.every((f, i) => {
      const g = gr[i], lf = f.words.length, lg = g.words.length;
      return Math.abs(lf - lg) <= Math.max(8, 0.25 * lf) && Math.abs(blCount(f) - blCount(g)) <= Math.max(2, 0.25 * blCount(f));
    });
    if (fits) gp.forEach((f, i) => { if (link(f, gr[i], 'link-order')) added++; });
  }
  return added;
};
const callSeqPass = () => {
  const cv = new Map();
  for (const [s1, s2] of pair) {
    const a = byP.get(s1), b = byR.get(s2);
    const ca = a.calls.filter(t => t !== undefined && byP.has(t)), cb = b.calls.filter(t => t !== undefined && byR.has(t));
    if (ca.length !== cb.length || ca.length === 0) continue;
    if (ca.some((t, i) => pair.has(t) && pair.get(t) !== cb[i])) continue;
    ca.forEach((t, i) => {
      if (pair.has(t) || rpair.has(cb[i])) return;
      let v = cv.get(t); if (!v) cv.set(t, v = new Map()); v.set(cb[i], (v.get(cb[i]) ?? 0) + 1);
    });
  }
  let added = 0;
  for (const [t, v] of cv) { if (v.size !== 1) continue; const [[u]] = [...v]; if (link(byP.get(t), byR.get(u), 'call-seq')) added++; }
  return added;
};
for (let round = 0; round < 16; round++) {
  const added = gapPass() + callSeqPass();
  if (!added) break;
  propagate();
}
// Resolved by contents: an unpaired canonical function whose masked bytes equal several release functions (tiny
// setters such as `stw r3, off(r13); blr`) pairs with the one candidate whose every formed data address and every
// call target is the mapped counterpart of the canonical one. Needs at least one such reference to decide.
{
  const voteOf = x => { const v = votes.get(x); if (!v) return undefined; const best = [...v].sort((p, q) => q[1] - p[1]); return best[0][1] === [...v.values()].reduce((n, c) => n + c, 0) ? best[0][0] : undefined; };
  let resolved = 0;
  for (const f of fP) {
    if (pair.has(f.s)) continue;
    const cands = (gR.get(f.hash) ?? []).filter(g => !rpair.has(g.s));
    if (cands.length === 0) continue;
    const fits = cands.filter(g => {
      let evidence = 0;
      for (let i = 0; i < f.words.length; i++) {
        if (f.refs[i]) {
          const want = voteOf(ea(f.refs[i], P.sda)); if (want === undefined) return false;
          if (!g.refs[i] || ea(g.refs[i], R.sda) !== want) return false; evidence++;
        }
        if (f.calls[i] !== undefined && byP.has(f.calls[i])) {
          const want = pair.get(f.calls[i]); if (want === undefined || g.calls[i] !== want) return false; evidence++;
        }
      }
      return evidence > 0;
    });
    if (fits.length === 1 && link(f, fits[0], 'resolved')) resolved++;
  }
  if (resolved) propagate();
}
const certainVotes = v => v.n === v.of || (v.n >= 20 && v.n >= 0.95 * v.of);
const unanimous = [...dataMap].filter(([, v]) => certainVotes(v)).sort((p, q) => p[0] - q[0]);
const sortedP = fP.map(f => f.s);
const contain = a => { let lo = 0, hi = sortedP.length - 1, r = -1; while (lo <= hi) { const m = (lo + hi) >> 1; if (sortedP[m] <= a) { r = m; lo = m + 1; } else hi = m - 1; } return r < 0 ? null : fP[r]; };

// Low memory, arenas, MEM2 and hardware are not part of main.dol and do not move between releases.
const inDol = a => a >= 0x80004000 && a < dolP.end;
function map(a) {
  if (!inDol(a)) return { from: hx(a), kind: 'fixed', to: hx(a), why: 'outside main.dol (same in every release)', sure: true };
  if (dolP.isText(a)) {
    const f = contain(a);
    if (f) {
      const off = a - f.s, p = pair.get(f.s);
      if (p !== undefined) {
        const g = byR.get(p);
        if (off === 0) return { from: hx(a), kind: 'func', to: hx(p), why: `${how.get(f.s)} ${hx(f.s)} (${f.words.length} ins) = ${hx(p)} (${g.words.length} ins)`, sure: true };
        if (f.words.length === g.words.length) return { from: hx(a), kind: 'code', to: hx(p + off), why: `inside ${how.get(f.s)} pair ${hx(f.s)} = ${hx(p)}, +0x${off.toString(16)}`, sure: true };
      }
      const d = dataMap.get(a);
      if (d && certainVotes(d)) return { from: hx(a), kind: 'code-ptr', to: hx(d.to), why: `code address formed by paired functions, ${d.n}/${d.of} votes`, sure: true };
      if (p === undefined) return { from: hx(a), kind: 'code', to: null, why: `in ${hx(f.s)}+0x${off.toString(16)}, function unpaired` };
      return { from: hx(a), kind: 'code', to: null, why: `in ${hx(f.s)}+0x${off.toString(16)}; partner ${hx(p)} differs in length (${f.words.length} vs ${byR.get(p).words.length} ins)` };
    }
    return { from: hx(a), kind: 'code', to: null, why: 'no canonical function' };
  }
  const d = dataMap.get(a);
  if (d) return { from: hx(a), kind: 'data', to: hx(d.to), why: `${d.n}/${d.of} votes${d.alt.length ? ' alt ' + d.alt.map(e => hx(e[0]) + 'x' + e[1]).join(',') : ''}`, sure: certainVotes(d) };
  // bracketed by the nearest unanimous neighbours (within 0x1000) that moved by the same delta
  let lo = null, hi = null;
  { let l = 0, h = unanimous.length - 1, r = -1; while (l <= h) { const m = (l + h) >> 1; if (unanimous[m][0] < a) { r = m; l = m + 1; } else h = m - 1; }
    if (r >= 0 && a - unanimous[r][0] < 0x1000) lo = unanimous[r]; if (r + 1 < unanimous.length && unanimous[r + 1][0] - a < 0x1000) hi = unanimous[r + 1]; }
  if (lo && hi && lo[1].to - lo[0] === hi[1].to - hi[0]) {
    const dl = lo[1].to - lo[0];
    return { from: hx(a), kind: 'data', to: hx((a + dl) >>> 0), why: `bracketed by ${hx(lo[0])} and ${hx(hi[0])}, both ${dl < 0 ? '-' : '+'}0x${Math.abs(dl).toString(16)}`, sure: true };
  }
  if (lo && a - lo[0] < 0x40) return { from: hx(a), kind: 'data', to: hx(lo[1].to + (a - lo[0])), why: `field +0x${(a - lo[0]).toString(16)} of ${hx(lo[0])} (${lo[1].n} votes)`, sure: false };
  return { from: hx(a), kind: 'data', to: null, why: 'no votes' };
}

const stats = { canonical: fP.length, release: fR.length, paired: pair.size, exact: [...how.values()].filter(h => h.startsWith('exact')).length,
  name: named, call: [...how.values()].filter(h => h === 'call').length, callSeq: [...how.values()].filter(h => h === 'call-seq').length, resolved: [...how.values()].filter(h => h === 'resolved').length, linkOrder: [...how.values()].filter(h => h === 'link-order').length, dataAddrs: dataMap.size };

const query = opt('--query');
if (query) { for (const a of query.split(/[,\s]+/).filter(Boolean)) console.log(JSON.stringify(map(parseInt(a, 16)))); process.exit(0); }
console.error(JSON.stringify(stats));

// ---- canonical addresses the runtime names -----------------------------------------------------------------------
const runtimeRoot = path.join(root, 'runtime');
const sites = new Map(); // addr -> Set(file)
const addSite = (a, file) => { (sites.get(a) ?? sites.set(a, new Set()).get(a)).add(file); };
const patterns = [
  /PPC_NATIVE_OVERRIDE(?:_VOID)?\s*\(\s*([0-9A-Fa-f]{8})\b/g,
  /REGISTER_(?:NATIVE|TRANSLATED)_[A-Z_]+\s*\(\s*0x([0-9A-Fa-f]{8})/g,
  /MKW_GADDR(?:_CT)?\s*\(\s*([0-9A-Fa-f]{8})\b/g,
  /MKW_GUEST_FUNC\s*\(\s*([0-9A-Fa-f]{8})\b/g,
];
const walk = dir => fs.readdirSync(dir, { withFileTypes: true }).flatMap(e => {
  const p = path.join(dir, e.name);
  if (e.isDirectory()) return e.name === 'third_party' || e.name === 'tests' ? [] : walk(p);
  return /\.(cpp|h|hpp|inc)$/.test(e.name) ? [p] : [];
});
for (const file of walk(runtimeRoot)) {
  const rel = path.relative(root, file).replace(/\\/g, '/');
  const text = fs.readFileSync(file, 'utf8').replace(/\/\*mkw:[0-9A-Fa-f]+\*\//g, '');
  if (rel.endsWith('guest_abi/guest_region.h')) continue;
  for (const re of patterns) for (const m of text.matchAll(re)) addSite(parseInt(m[1], 16), rel);
}
// project tables the release needs too
const readRows = file => fs.existsSync(file) ? fs.readFileSync(file, 'utf8').split(/\r?\n/) : [];
const sdkRows = readRows(path.join(pdir(canonicalId), 'sdk_names.tsv'));
const nativeRows = readRows(path.join(pdir(canonicalId), 'native_entries.tsv'));
for (const line of [...sdkRows, ...nativeRows]) { const m = line.match(/^([0-9a-fA-F]{8})\t/); if (m) addSite(parseInt(m[1], 16), `projects/${canonicalId}/${line === sdkRows.find(l => l === line) ? 'sdk_names.tsv' : 'native_entries.tsv'}`); }

const rows = [], missing = [];
for (const a of [...sites.keys()].sort((x, y) => x - y)) {
  const r = map(a);
  if (r.kind === 'fixed') continue;
  if (r.to && r.sure) rows.push([hx(a), r.to, r.kind, r.why]);
  else missing.push({ ...r, files: [...sites.get(a)].sort() });
}
// Also every paired function start and every unanimous data address, so later runtime code can use them without a
// re-run. Rows are certain by construction.
const seen = new Set(rows.map(r => r[0]));
for (const [s1, s2] of pair) if (!seen.has(hx(s1))) { rows.push([hx(s1), hx(s2), 'func', how.get(s1)]); seen.add(hx(s1)); }
for (const [x, v] of unanimous) if (inDol(x) && !seen.has(hx(x))) { rows.push([hx(x), hx(v.to), 'data', `${v.n}/${v.of} votes`]); seen.add(hx(x)); }
rows.sort((p, q) => parseInt(p[0], 16) - parseInt(q[0], 16));

const header = [
  `# Canonical (${P.gameId}, projects/${canonicalId}) -> ${R.gameId} (projects/${releaseId}) guest address map.`,
  '# Generated by tools/release-port.mjs; do not edit (add evidence to address_overrides.tsv instead).',
  '# CANONICAL<TAB>RELEASE<TAB>kind<TAB>evidence. The translator remaps the runtime\'s registrations through it and emits it',
  '# into generated/RuntimeConfig.h for MKW_GADDR. Addresses outside main.dol are the same in every release.',
];
// Manual overrides (address_overrides.tsv): CANONICAL<TAB>RELEASE|none<TAB>evidence. They win over the matcher.
const overridesPath = path.join(pdir(releaseId), 'address_overrides.tsv');
const overrides = new Map();
for (const line of readRows(overridesPath)) {
  const m = line.match(/^([0-9a-fA-F]{8})\t([0-9a-fA-F]{8}|none)\t(.*)$/); if (m) overrides.set(m[1].toUpperCase(), { to: m[2], why: m[3] });
}
const finalRows = rows.filter(r => !overrides.has(r[0]));
for (const [from, o] of overrides) if (o.to !== 'none') finalRows.push([from, o.to.toUpperCase(), 'override', o.why]);
finalRows.sort((p, q) => parseInt(p[0], 16) - parseInt(q[0], 16));
// A release address must not be the counterpart of two canonical addresses (bad votes from computed addresses):
// drop every row of such a conflict, and report it when the runtime uses one of them.
const claims = new Map();
for (const r of finalRows) (claims.get(r[1]) ?? claims.set(r[1], []).get(r[1])).push(r);
const conflicted = new Set();
for (const [, rs] of claims) if (rs.length > 1 && !rs.some(r => r[2] === 'override')) for (const r of rs) conflicted.add(r[0]);
for (const from of conflicted) if (sites.has(parseInt(from, 16))) missing.push({ from, kind: 'conflict', to: null, why: 'release address claimed by another canonical address', files: [...sites.get(parseInt(from, 16))].sort() });
for (let i = finalRows.length - 1; i >= 0; i--) if (conflicted.has(finalRows[i][0])) finalRows.splice(i, 1);
console.error(`dropped ${conflicted.size} conflicting rows`);
fs.writeFileSync(path.join(pdir(releaseId), 'address_map.tsv'), header.join('\n') + '\n' + finalRows.map(r => r.join('\t')).join('\n') + '\n');

const stillMissing = missing.filter(m => !overrides.has(m.from));
const report = [
  `# ${R.gameId} address map report`, '',
  `Generated by tools/release-port.mjs --release ${releaseId}. Matcher: ${JSON.stringify(stats)}.`, '',
  `${finalRows.length} rows in address_map.tsv. ${stillMissing.length} canonical addresses the runtime names have no certain counterpart`,
  'and no row in address_overrides.tsv. At run time MKW_GADDR yields the poison 0xF1xxxxxx for them and a native',
  'registered there is skipped (the release\'s translated code runs instead).', '',
  '| canonical | kind | candidate | why | used in |', '|---|---|---|---|---|',
  ...stillMissing.map(m => `| ${m.from} | ${m.kind} | ${m.to ?? ''} | ${m.why} | ${m.files.join(', ')} |`), '',
];
fs.writeFileSync(path.join(pdir(releaseId), 'address_map_report.md'), report.join('\n'));

// ---- ported project tables ---------------------------------------------------------------------------------------
const mapped = new Map(finalRows.map(r => [r[0], r[1]]));
const portTable = (lines, file, title) => {
  const out = [`# ${title} for ${R.gameId}: projects/${canonicalId}/${file} ported through address_map.tsv by tools/release-port.mjs.`];
  let kept = 0, dropped = 0;
  for (const line of lines) {
    if (!line.trim() || line.startsWith('#')) continue;
    const cols = line.split('\t'); const a0 = parseInt(cols[0], 16); const to = inDol(a0) ? mapped.get(cols[0].toUpperCase()) : cols[0];
    if (!to) { dropped++; out.push(`# no ${R.gameId} counterpart: ${line}`); continue; }
    out.push([to.toLowerCase(), cols[1], `RIPEAF ${cols[0]} (${cols.slice(2).join(' ').slice(0, 120)})`].join('\t')); kept++;
  }
  fs.writeFileSync(path.join(pdir(releaseId), file), out.join('\n') + '\n');
  return { kept, dropped };
};
const sdk = portTable(sdkRows, 'sdk_names.tsv', 'Manual RVL SDK names');
const nat = portTable(nativeRows, 'native_entries.tsv', 'OPUA-native registrations at non-function-start addresses');
const pairsDir = path.join(root, 'build', 'release-port', releaseId); fs.mkdirSync(pairsDir, { recursive: true });
fs.writeFileSync(path.join(pairsDir, 'release_pairs.json'), JSON.stringify({ stats,
  funcs: Object.fromEntries([...pair].map(([a, b]) => [hx(a), [hx(b), how.get(a)]])),
  data: Object.fromEntries(unanimous.map(([a, d]) => [hx(a), [hx(d.to), d.n]])) }));
console.log(JSON.stringify({ rows: finalRows.length, runtimeSites: sites.size, missing: stillMissing.length, sdkNames: sdk, nativeEntries: nat }));
