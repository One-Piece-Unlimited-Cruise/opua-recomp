// Checks every HLE binding in the rebound runtime against the OPUA function map.
//   node tools/check-bindings.mjs [--list]
// For each registration site (PPC_NATIVE_OVERRIDE[_VOID] / REGISTER_NATIVE_*) that carries an OPUA address:
//   - the OPUA address must be a function start in projects/<project>/MAP.txt,
//   - the OPUA name must normalize to the MKWii symbol the upstream site was bound to, unless the address comes
//     from projects/<project>/rebind_overrides.tsv (then the override note is the evidence),
//   - no two registrations may bind the same OPUA address.
// An OPUA-native registration (no /*mkw:*/ marker) may also sit at an address listed in projects/<project>/native_entries.tsv:
//   slot  = code-free address below the first MAP entry, thunk = 4-aligned address inside a MAP entry (a merged `b` thunk).
// A project for another release (recomp.yml runtime.address_map, tools/release-port.mjs) is checked through its map: the
// runtime's canonical (NTSC-U, projects/opua) address must map to a function start (or native entry) of the release, the
// release's SDK name must not contradict the canonical one, and no two registrations may land on one release address.
// Registrations without a counterpart, or in a file gated on one of the release's runtime.disabled_features, are not
// registered by the runtime on that release; they are listed as skipped.
// Exit code 1 when any binding fails. Also prints the binding table with --list.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const rd = f => fs.readFileSync(path.join(root, f), 'utf8');
const project = (i => i >= 0 ? process.argv[i + 1] : undefined)(process.argv.indexOf('--project')) ?? process.env.OPUA_PROJECT ?? 'opua';
const norm = n => {
  n = n.replace(/^RVL::/, '');
  const m = n.match(/^(__)?([A-Za-z0-9]+)::(.*)$/); if (!m) return n;
  const [, pre = '', lib, rest] = m; const r = rest.split('::'); const last = r.pop(); const mid = r.join('');
  if (last.startsWith('__')) return '__' + lib + mid + last.slice(2);
  return pre + lib + mid + last;
};
const mkw = new Map(); for (const l of rd('projects/mkwii-reference/MAP.txt').split('\n')) { const [a, n] = l.trim().split(/\s+/); if (a && n && !n.startsWith('0x')) mkw.set(a.toUpperCase(), n); }
const opuaName = new Map(); const starts = new Set();
for (const l of rd(`projects/${project}/MAP.txt`).split('\n')) {
  const [a, n] = l.trim().split(/\s+/); if (!a || a.startsWith('#')) continue; starts.add(a.toUpperCase());
  if (n && !n.startsWith('0x')) opuaName.set(a.toUpperCase(), n.startsWith('g_') ? norm(n.slice(2).replace(/__/g, '::').replace(/^::/, '__')) : n);
}
const firstStart = Math.min(...[...starts].map(a => parseInt(a, 16)));
const nativeEntries = new Map();
for (const l of rd(`projects/${project}/native_entries.tsv`).split('\n')) { if (!l.trim() || l.startsWith('#')) continue; const [a, k, note] = l.split('\t'); nativeEntries.set(a.trim().toUpperCase(), { kind: (k ?? '').trim(), note: (note ?? '').trim(), used: false }); }
const nativeProblem = (addr, e) => {
  const v = parseInt(addr, 16);
  if (e.kind === 'slot') return v < firstStart ? null : 'native_entries.tsv slot is not below the first MAP entry';
  if (e.kind === 'thunk') return v > firstStart && v % 4 === 0 ? null : 'native_entries.tsv thunk is not a 4-aligned address inside a MAP entry';
  return `native_entries.tsv kind '${e.kind}' is not slot or thunk`;
};
// Another release: canonical address -> release address, the canonical names, and the gated runtime features.
const yml = rd(`projects/${project}/recomp.yml`);
const addressMapRel = yml.match(/^\s+address_map:\s*(\S+)/m)?.[1];
const disabled = new Set([...(yml.match(/^\s+disabled_features:\s*\n((?:\s+-\s*\S+\s*\n?)+)/m)?.[1] ?? '').matchAll(/-\s*(\S+)/g)].map(m => m[1]));
const toRelease = new Map(); const canonicalName = new Map();
if (addressMapRel) {
  for (const l of rd(addressMapRel).split('\n')) { if (!l.trim() || l.startsWith('#')) continue; const [a, b, kind, why] = l.split('\t'); toRelease.set(a.toUpperCase(), { to: b.toUpperCase(), why: `${kind} ${why ?? ''}`.trim() }); }
  for (const l of rd('projects/opua/MAP.txt').split('\n')) { const [a, n] = l.trim().split(/\s+/); if (a && n && !a.startsWith('#') && !n.startsWith('0x') && !n.startsWith('g_')) canonicalName.set(a.toUpperCase(), n); }
}
const inDol = a => { const v = parseInt(a, 16); return v >= 0x80004000 && v < 0x8069DFA8; };
const gateOf = src => src.match(/^[ \t]*#define[ \t]+OPUA_NATIVE_GATE[ \t]+OPUA_RELEASE_FEATURE\((\w+)\)/m)?.[1];
const overrides = new Map();
if (!addressMapRel) for (const l of rd(`projects/${project}/rebind_overrides.tsv`).split('\n')) { if (!l.trim() || l.startsWith('#')) continue; const [a, t, note] = l.split('\t'); overrides.set(a.toUpperCase(), { t: t.trim(), note: (note ?? '').trim() }); }

const files = [];
const walk = d => { for (const e of fs.readdirSync(d, { withFileTypes: true })) { const p = path.join(d, e.name); if (e.isDirectory()) walk(p); else if (/\.(cpp|h|hpp|inc)$/.test(e.name)) files.push(p); } };
walk(path.join(root, 'runtime/src'));
const re = /(?<![A-Za-z_])(PPC_NATIVE_OVERRIDE(?:_VOID)?|REGISTER_NATIVE_(?:FUNCTION(?:_AS)?|WRAPPER_AS|REPLACEMENT_AS))\(\s*(?:0x)?([0-9A-Fa-f]{8})(?: \/\*mkw:([0-9A-Fa-f]{8})\*\/)?\s*,\s*([A-Za-z_][A-Za-z0-9_]*)/g;
const rows = []; const seen = new Map(); let bad = 0; let skipped = 0;
for (const f of files.sort()) {
  const rel = path.relative(root, f).split(path.sep).join('/');
  const src = fs.readFileSync(f, 'utf8');
  const gate = gateOf(src);
  for (const m of src.matchAll(re)) {
    if (/^\s*#\s*define/.test(src.slice(src.lastIndexOf('\n', m.index) + 1, m.index + 1))) continue;
    const [, macro, canonicalRaw, mkwRaw, sym] = m; const canonical = canonicalRaw.toUpperCase(); let mk = mkwRaw?.toUpperCase();
    let addr = canonical; let releaseEvidence;
    if (addressMapRel) {
      if (gate && disabled.has(gate)) { const slot = nativeEntries.get(canonical); if (slot) slot.used = true; skipped++; rows.push({ addr: canonical, mk: mk ?? '-', sym, file: rel, ok: true, evidence: `skipped: feature ${gate} is off in ${project}` }); continue; }
      const row = inDol(canonical) ? toRelease.get(canonical) : { to: canonical, why: 'outside main.dol' };
      if (!row) { skipped++; rows.push({ addr: canonical, mk: mk ?? '-', sym, file: rel, ok: true, evidence: `skipped: no ${project} counterpart (base translation runs)` }); continue; }
      addr = row.to; releaseEvidence = `NTSC-U ${canonical} -> ${addr} (${row.why})`;
      mk = undefined;  // the MKWii marker belongs to the canonical rebind; the map row is this release's evidence
    }
    const problems = [];
    if (!mk && !releaseEvidence) problems.push('no /*mkw:*/ marker (OPUA-native registration: check by hand)');
    if (releaseEvidence) {
      const want = canonicalName.get(canonical), have = opuaName.get(addr);
      if (want && have && !have.startsWith('g_') && have !== want) problems.push(`SDK name ${have} contradicts canonical ${want}`);
    }
    const ne = !mk && !starts.has(addr) ? nativeEntries.get(addr) : undefined;
    if (ne) { ne.used = true; const p = nativeProblem(addr, ne); if (p) problems.push(p); }
    else if (releaseEvidence && nativeEntries.has(addr)) nativeEntries.get(addr).used = true;  // a merged thunk of RIPEAF that is a MAP entry of its own here
    else if (!starts.has(addr)) problems.push('not a function start in MAP.txt');
    const ov = mk && overrides.get(mk);
    const want = mk ? norm(mkw.get(mk) ?? '') : '';
    const have = opuaName.get(addr) ?? '';
    let evidence = releaseEvidence;
    if (ov && ov.t.toUpperCase() === addr) evidence = `override: ${ov.note}`;
    else if (want && have === want) evidence = `name: ${have}`;
    else if (mk) problems.push(`name mismatch: OPUA '${have || '?'}' vs MKWii '${want || '?'}'`);
    if (seen.has(addr)) problems.push(`also bound at ${seen.get(addr)}`); else seen.set(addr, `${rel} ${sym}`);
    const okNative = !mk && !releaseEvidence && problems.length === 1 && (starts.has(addr) || !!ne);
    if (okNative && ne) evidence = `${ne.kind}: ${ne.note}`;
    if (problems.length && !okNative) bad++;
    rows.push({ addr, mk: mk ?? '-', sym, file: rel, ok: !problems.length || okNative, evidence: evidence ?? problems.join('; ') });
  }
}
if (process.argv.includes('--list')) for (const r of rows.sort((a, b) => a.addr.localeCompare(b.addr))) console.log(`${r.ok ? 'ok ' : 'BAD'} ${r.addr} mkw:${r.mk} ${r.sym} ${r.file} :: ${r.evidence}`);
for (const [a, e] of nativeEntries) if (!e.used) { bad++; console.log(`BAD ${a} native_entries.tsv entry with no OPUA-native registration`); }
console.log(JSON.stringify({ bindings: rows.length, ok: rows.filter(r => r.ok).length, bad, ...(addressMapRel ? { skipped } : {}) }));
process.exit(bad ? 1 : 0);
