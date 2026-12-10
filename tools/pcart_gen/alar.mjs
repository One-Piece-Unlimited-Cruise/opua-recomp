// OPUA ALAR v2 / ALIG / ALTX / TPL reader + GX decoders + PNG writer (vault references/alar, alig, altx).
import fs from 'node:fs';
import zlib from 'node:zlib';

export function readAlar(buf) {
  if (buf.toString('latin1', 0, 4) !== 'ALAR') return null;
  const ver = buf[4], flags = buf[5];
  const le = !(flags & 0x80);
  const u16 = o => (le ? buf.readUInt16LE(o) : buf.readUInt16BE(o));
  const u32 = o => (le ? buf.readUInt32LE(o) : buf.readUInt32BE(o));
  if (ver !== 2) return { ver, flags, entries: [] };
  const n = u16(6), entries = [];
  for (let i = 0; i < n; i++) {
    const o = 0x10 + i * 0x10;
    const fileId = u32(o), off = u32(o + 4), size = u32(o + 8), ef = u32(o + 12);
    let name = null;
    if (ef & 0x80000000) { const nb = buf.subarray(off - 0x22, off - 2); name = nb.toString('latin1').replace(/\0.*$/s, ''); }
    entries.push({ index: i, fileId, role: fileId >>> 24, id: fileId & 0xffffff, off, size, name, data: buf.subarray(off, off + size) });
  }
  return { ver, flags, le, entries };
}

// ---- GX decoders → RGBA Uint8Array ----
const c565 = v => [((v >> 11) & 31) * 255 / 31 | 0, ((v >> 5) & 63) * 255 / 63 | 0, (v & 31) * 255 / 31 | 0];
function blocks(w, h, bw, bh, fn) { for (let by = 0; by < h; by += bh) for (let bx = 0; bx < w; bx += bw) fn(bx, by); }
const al = (v, a) => (v + a - 1) & ~(a - 1);
export function gxSize(fmt, w, h) {
  switch (fmt) {
    case 'I4': case 'CMPR': return Math.max(32, al(w, 8) * al(h, 8) / 2);
    case 'I8': case 'IA4': return Math.max(32, al(w, 8) * al(h, 4));
    case 'IA8': case 'RGB565': case 'RGB5A3': return Math.max(32, al(w, 4) * al(h, 4) * 2);
    case 'RGBA8': return Math.max(64, al(w, 4) * al(h, 4) * 4);
  }
  throw new Error(fmt);
}
export function gxDecode(fmt, w, h, d) {
  const out = new Uint8Array(w * h * 4);
  const put = (x, y, r, g, b, a) => { if (x < w && y < h) { const i = (y * w + x) * 4; out[i] = r; out[i + 1] = g; out[i + 2] = b; out[i + 3] = a; } };
  let p = 0;
  if (fmt === 'CMPR') {
    blocks(w, h, 8, 8, (bx, by) => {
      for (let s = 0; s < 4; s++) {
        const sx = bx + (s & 1) * 4, sy = by + (s >> 1) * 4;
        const a = (d[p] << 8) | d[p + 1], b = (d[p + 2] << 8) | d[p + 3];
        const ca = c565(a), cb = c565(b), pal = [[...ca, 255], [...cb, 255]];
        if (a > b) { pal.push([0, 1, 2].map(i => (2 * ca[i] + cb[i]) / 3 | 0).concat(255)); pal.push([0, 1, 2].map(i => (ca[i] + 2 * cb[i]) / 3 | 0).concat(255)); }
        else { pal.push([0, 1, 2].map(i => (ca[i] + cb[i]) / 2 | 0).concat(255)); pal.push([0, 1, 2].map(i => (ca[i] + 2 * cb[i]) / 3 | 0).concat(0)); }
        for (let y = 0; y < 4; y++) { const row = d[p + 4 + y]; for (let x = 0; x < 4; x++) { const c = pal[(row >> (6 - 2 * x)) & 3]; put(sx + x, sy + y, ...c); } }
        p += 8;
      }
    });
  } else if (fmt === 'I4') {
    blocks(w, h, 8, 8, (bx, by) => { for (let y = 0; y < 8; y++) for (let x = 0; x < 8; x += 2) { const v = d[p++]; const a = (v >> 4) * 17, b = (v & 15) * 17; put(bx + x, by + y, a, a, a, 255); put(bx + x + 1, by + y, b, b, b, 255); } });
  } else if (fmt === 'I8') {
    blocks(w, h, 8, 4, (bx, by) => { for (let y = 0; y < 4; y++) for (let x = 0; x < 8; x++) { const v = d[p++]; put(bx + x, by + y, v, v, v, 255); } });
  } else if (fmt === 'IA4') {
    blocks(w, h, 8, 4, (bx, by) => { for (let y = 0; y < 4; y++) for (let x = 0; x < 8; x++) { const v = d[p++]; const i = (v & 15) * 17; put(bx + x, by + y, i, i, i, (v >> 4) * 17); } });
  } else if (fmt === 'IA8') {
    blocks(w, h, 4, 4, (bx, by) => { for (let y = 0; y < 4; y++) for (let x = 0; x < 4; x++) { const a = d[p], i = d[p + 1]; p += 2; put(bx + x, by + y, i, i, i, a); } });
  } else if (fmt === 'RGB565') {
    blocks(w, h, 4, 4, (bx, by) => { for (let y = 0; y < 4; y++) for (let x = 0; x < 4; x++) { const v = (d[p] << 8) | d[p + 1]; p += 2; put(bx + x, by + y, ...c565(v), 255); } });
  } else if (fmt === 'RGB5A3') {
    blocks(w, h, 4, 4, (bx, by) => { for (let y = 0; y < 4; y++) for (let x = 0; x < 4; x++) { const v = (d[p] << 8) | d[p + 1]; p += 2;
      if (v & 0x8000) put(bx + x, by + y, ((v >> 10) & 31) * 255 / 31 | 0, ((v >> 5) & 31) * 255 / 31 | 0, (v & 31) * 255 / 31 | 0, 255);
      else put(bx + x, by + y, ((v >> 8) & 15) * 17, ((v >> 4) & 15) * 17, (v & 15) * 17, ((v >> 12) & 7) * 255 / 7 | 0); } });
  } else if (fmt === 'RGBA8') {
    blocks(w, h, 4, 4, (bx, by) => { for (let y = 0; y < 4; y++) for (let x = 0; x < 4; x++) { const i = (y * 4 + x) * 2; const a = d[p + i], r = d[p + i + 1], g = d[p + 32 + i], b = d[p + 32 + i + 1]; put(bx + x, by + y, r, g, b, a); } p += 64; });
  } else throw new Error('fmt ' + fmt);
  return out;
}

const ALIG_FMT = { G5A3: ['RGB5A3'], GC32: ['RGBA8'], GCCP: ['CMPR'], GCI4: ['I4'], GCI8: ['I8'], GIA4: ['IA4'], GIA8: ['IA8'], G565: ['RGB565'],
  GACC: ['CMPR', 'CMPR'], GA4C: ['CMPR', 'I4'], GA8C: ['CMPR', 'I8'], GAC5: ['RGB565', 'CMPR'], GA45: ['RGB565', 'I4'], GA85: ['RGB565', 'I8'] };
export function readAlig(d) {
  if (d.toString('latin1', 0, 4) !== 'ALIG') return null;
  const fourcc = d.toString('latin1', 8, 12), w = d.readUInt16LE(0x10), h = d.readUInt16LE(0x12);
  const fm = ALIG_FMT[fourcc]; if (!fm || d[4] !== 2) return { fourcc, w, h, rgba: null };
  const base = d.readUInt32LE(0x1c);
  const c = gxDecode(fm[0], w, h, d.subarray(base));
  if (fm[1]) { const l2 = d.readUInt32BE(0x20); const a = gxDecode(fm[1], w, h, d.subarray(base + l2)); for (let i = 0; i < w * h; i++) c[i * 4 + 3] = a[i * 4 + 1]; }
  return { fourcc, w, h, rgba: c };
}
const TPL_FMT = { 0: 'I4', 1: 'I8', 2: 'IA4', 3: 'IA8', 4: 'RGB565', 5: 'RGB5A3', 6: 'RGBA8', 14: 'CMPR' };
export function readTpl(d) {
  if (d.readUInt32BE(0) !== 0x0020af30) return null;
  const tab = d.readUInt32BE(8), ih = d.readUInt32BE(tab);
  const h = d.readUInt16BE(ih), w = d.readUInt16BE(ih + 2), f = d.readUInt32BE(ih + 4), off = d.readUInt32BE(ih + 8);
  const fmt = TPL_FMT[f]; if (!fmt) return { fourcc: 'TPL' + f, w, h, rgba: null };
  return { fourcc: 'TPL:' + fmt, w, h, rgba: gxDecode(fmt, w, h, d.subarray(off)) };
}
export function readAltx(d) {
  if (d.toString('latin1', 0, 4) !== 'ALTX') return null;
  const flags = d[5], n = d.readUInt16BE(6), imgOff = d.readUInt32BE(8), tab = d.readUInt16BE(0xc);
  const entries = [];
  let p = tab;
  for (let i = 0; i < n; i++) {
    const id = d.readUInt32BE(p), fc = d.readUInt16BE(p + 4), fl = d.readUInt16BE(p + 6);
    let name = null; if (d[p + 6] & 0x80) name = d.toString('latin1', p - 0x20, p).replace(/\0.*$/s, '');
    const frames = []; for (let k = 0; k < fc; k++) { const q = p + 8 + k * 8; frames.push({ x: d.readUInt16BE(q), y: d.readUInt16BE(q + 2), w: d.readUInt16BE(q + 4), h: d.readUInt16BE(q + 6) }); }
    entries.push({ id, fc, fl, name, frames, at: p });
    p += 8 + fc * 8 + fc * 4;
    if (name !== null || (i + 1 < n && d[p + 6 + 0x20] & 0x80)) { /* names sit before entries; stride handled by next search */ }
  }
  let img = null;
  if (!(flags & 2)) img = readAlig(d.subarray(imgOff)) ?? readTpl(d.subarray(imgOff));
  else img = { ref: d.readUInt32BE(imgOff) };
  return { flags, n, imgOff, tab, entries, img };
}

// ---- PNG ----
const crcT = new Int32Array(256).map((_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c; });
const crc = b => { let c = -1; for (const x of b) c = crcT[(c ^ x) & 255] ^ (c >>> 8); return (c ^ -1) >>> 0; };
function chunk(t, data) { const len = Buffer.alloc(4); len.writeUInt32BE(data.length); const td = Buffer.concat([Buffer.from(t, 'latin1'), data]); const c = Buffer.alloc(4); c.writeUInt32BE(crc(td)); return Buffer.concat([len, td, c]); }
export function png(w, h, rgba) {
  const raw = Buffer.alloc((w * 4 + 1) * h);
  for (let y = 0; y < h; y++) { raw[y * (w * 4 + 1)] = 0; Buffer.from(rgba.buffer, rgba.byteOffset + y * w * 4, w * 4).copy(raw, y * (w * 4 + 1) + 1); }
  const ih = Buffer.alloc(13); ih.writeUInt32BE(w); ih.writeUInt32BE(h, 4); ih[8] = 8; ih[9] = 6;
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', ih), chunk('IDAT', zlib.deflateSync(raw)), chunk('IEND', Buffer.alloc(0))]);
}
export function readPng(buf) {
  let p = 8, w, h, idat = [];
  while (p < buf.length) { const len = buf.readUInt32BE(p), t = buf.toString('latin1', p + 4, p + 8), d = buf.subarray(p + 8, p + 8 + len);
    if (t === 'IHDR') { w = d.readUInt32BE(0); h = d.readUInt32BE(4); if (d[8] !== 8 || d[9] !== 6) throw new Error('png: rgba8 only'); }
    if (t === 'IDAT') idat.push(d); p += 12 + len; }
  const raw = zlib.inflateSync(Buffer.concat(idat)), out = new Uint8Array(w * h * 4), st = w * 4;
  for (let y = 0; y < h; y++) { const f = raw[y * (st + 1)], row = raw.subarray(y * (st + 1) + 1, (y + 1) * (st + 1));
    for (let x = 0; x < st; x++) { const a = x >= 4 ? out[y * st + x - 4] : 0, b = y ? out[(y - 1) * st + x] : 0, c = x >= 4 && y ? out[(y - 1) * st + x - 4] : 0;
      let v = row[x]; if (f === 1) v += a; else if (f === 2) v += b; else if (f === 3) v += (a + b) >> 1; else if (f === 4) { const pp = a + b - c, pa = Math.abs(pp - a), pb = Math.abs(pp - b), pc = Math.abs(pp - c); v += pa <= pb && pa <= pc ? a : pb <= pc ? b : c; }
      out[y * st + x] = v & 255; } }
  return { w, h, rgba: out };
}

export function gclz(d) {
  if (d.toString('latin1', 0, 4) !== 'GCLZ') return d;
  // GCLZ header then LZ10 (vault references/gclz). Find the 0x10 byte.
  let p = 4; while (d[p] !== 0x10 && p < 16) p++;
  const size = d[p + 1] | (d[p + 2] << 8) | (d[p + 3] << 16); p += 4;
  const out = Buffer.alloc(size); let o = 0;
  while (o < size) { const fl = d[p++]; for (let b = 7; b >= 0 && o < size; b--) { if (fl & (1 << b)) { const x = d[p++], y = d[p++]; const len = (x >> 4) + 3, disp = ((x & 15) << 8 | y) + 1; for (let k = 0; k < len; k++, o++) out[o] = out[o - disp]; } else out[o++] = d[p++]; } }
  return out;
}

export function imageOf(e) {
  const d = e.data;
  return readAlig(d) ?? readTpl(d);
}
