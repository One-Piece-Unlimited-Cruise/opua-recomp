// PC button art for One Piece Unlimited Adventure (RIPEAF and RIPJAF), drawn in the browser by tools/pcart_gen (not in the game).
// Every picture that shows a Wii Remote / Nunchuk button is drawn again with the key or mouse button that the
// recompilation's keyboard / mouse scheme sends for that button (runtime/src/hle/opua/wiimote_opua.cpp kBindings, fixed
// bindings). The kinds icon / circle / strip / tuika are the Unlimited Cruise 1 Play tab's PcArt recipes
// (the UC1 recompilation's programs/apps/play/web/play/ui/pcart.js), the glyphs its keyglyph.js; `compose` is new for OPUA (a button
// inside a bar, the fishing PlayGuide panels). Vault: entities/button-art.
import { GREY, TEAL, bindGlyph, glyphW, isMouse, arrow, burst } from './keyglyph.js';

// The first binding of each action in wiimote_opua.cpp kBindings (code: the Play app's KeyboardEvent.code naming,
// label: its keyLabel()).
export const KEYS = {
  attack: { code: 'Mouse0', label: 'LMB' },       // A (field: attack)
  jump: { code: 'Space', label: 'Space' },        // B
  dodge: { code: 'ShiftLeft', label: 'Shift' },   // C in menus; field: tap = A+B, hold = the C dash macro
  shake: { code: 'Mouse2', label: 'RMB' },        // a held Remote swing
  skill1: { code: 'KeyQ', label: 'Q' },           // the macro C, then C + A (Break Shot row 7 "C + A")
  skill2: { code: 'KeyR', label: 'R' },           // the macro C, then C + shake (row 8 "C + shake")
  lockOn: { code: 'Mouse1', label: 'MMB' },       // Z
  interact: { code: 'KeyE', label: 'E' },         // A (confirm, check)
  look: { code: 'KeyV', label: 'V' },             // 1
  charSelect: { code: 'KeyC', label: 'C' },       // − (field)
  pause: { code: 'Escape', label: 'Esc' },        // + (field); B in menus
  menu: { code: 'Tab', label: 'Tab' },            // + (always)
  back: { code: 'Escape', label: 'Esc' },         // B in menus: Esc's Pause macro sends B while a menu is up (Back's own key is Backspace)
  minus: { code: 'KeyX', label: 'X' },            // − (menus)
  move: { code: null, label: 'WASD' },            // the Control Stick
  dpadLR: { code: null, label: '←→' },            // D-pad left / right
  dpadUD: { code: null, label: '↑↓' },            // D-pad up / down
  dpad: { code: null, label: '↑↓←→' },
};

const pixels = im => ({ f: { x: 0, y: 0, w: im.w, h: im.h }, d: im.canvas.getContext('2d').getImageData(0, 0, im.w, im.h).data });
const isWhite = (d, i) => d[i] > 200 && d[i + 1] > 200 && d[i + 2] > 200 && d[i + 3] > 200;
const canvas = (w, h) => { const c = document.createElement('canvas'); c.width = Math.max(1, Math.ceil(w)); c.height = Math.max(1, Math.ceil(h)); return c; };
const out = c => ({ canvas: c, w: c.width, h: c.height });

export class PcArt {
  bind(k) { if (k === '+') return { plus: true }; const b = KEYS[k]; if (!b) throw new Error('no key for ' + k); return b; }
  make(img, spec) {
    const keys = (spec.keys ?? []).map(k => this.bind(k));
    return this[spec.kind](img, spec, keys);
  }

  // Glyphs side by side; returns the drawn width (measure only when g is null).
  row(g, x, y, keys, h, pal, gap = 3) {
    let w = 0;
    keys.forEach((k, i) => {
      if (i) w += gap;
      if (k.plus) { if (g) plusSign(g, x + w, y, h); w += Math.round(h * 0.55); return; }
      w += g ? bindGlyph(g, x + w, y, k.code, k.label, h, pal) : glyphW(this.mg, k.code, k.label, h);
    });
    return w;
  }
  get mg() { return (this._mg ||= canvas(1, 1).getContext('2d')); }
  rowW(keys, h, gap = 3) { return this.row(null, 0, 0, keys, h, null, gap); }

  // The whole picture is the key (pressed: 3 px lower). spec.fh sizes the key as a picture of that height, spec.min
  // keeps a minimum key height.
  icon(img, spec, keys) {
    const { f } = pixels(img), anyMouse = keys.some(k => isMouse(k.code)), fh = spec.fh ?? f.h;
    if (spec.box) {
      // A key of cap height spec.kh centred in a box of the picture's size (the tutorial's 50 x 50 icons, whose
      // button art is about 32 px across); the box widens only when the keys need it.
      const h = Math.round(spec.kh / (anyMouse ? 30 / 22 : 1)), gw = this.rowW(keys, h), W = Math.max(f.w, gw + 4), H = f.h;
      const c = canvas(W, H), g = c.getContext('2d'), th = anyMouse ? h * 30 / 22 : h;
      this.row(g, Math.round((W - gw) / 2), Math.round((H - th) / 2 + (anyMouse ? 4 * h / 22 : 0)) + (spec.dy ?? 0), keys, h, GREY);
      return out(c);
    }
    const h = Math.max(spec.min ?? 12, Math.round((fh - (spec.pressed || spec.menu ? 5 : 4)) / (anyMouse ? 30 / 22 : 1)));
    const gw = this.rowW(keys, h), W = Math.max(spec.keepW ? f.w : 0, gw + 4), H = Math.max(fh, Math.ceil(h * (anyMouse ? 30 / 22 : 1)) + 4), c = canvas(W, H), g = c.getContext('2d');
    const y = (anyMouse ? 4 * h / 22 : 0) + (spec.pressed ? 3 : 1) + (spec.dy ?? 0);
    this.row(g, Math.round((W - gw) / 2), y, keys, h, spec.pal === 'teal' ? TEAL : GREY);
    return out(c);
  }

  // A button inside a bigger picture: the key covers the button's white fill and outline. The button is the white
  // (every channel above spec.white, default 200) found in columns xmin..xmax (and rows ymin..ymax).
  circle(img, spec, keys) {
    const { f, d } = pixels(img), t = spec.white ?? 200;
    const light = i => d[i] > t && d[i + 1] > t && d[i + 2] > t && d[i + 3] > 200;
    let x0 = 1e9, y0 = 1e9, x1 = -1, y1 = -1;
    for (let y = spec.ymin ?? 0; y < Math.min(f.h, spec.ymax ?? f.h); y++) for (let x = spec.xmin ?? 0; x < Math.min(f.w, spec.xmax); x++) if (light((y * f.w + x) * 4)) { x0 = Math.min(x0, x); x1 = Math.max(x1, x); y0 = Math.min(y0, y); y1 = Math.max(y1, y); }
    if (x1 < 0) throw new Error('circle: no button found');
    const c = canvas(img.w, img.h), g = c.getContext('2d'); g.drawImage(img.canvas, 0, 0);
    const mouse = keys.some(k => isMouse(k.code)), h = Math.round((y1 - y0 + 7) / (mouse ? 30 / 22 : 1)), gw = this.rowW(keys, h);
    const cx = (x0 + x1 + 1) / 2, cy = (y0 + y1 + 1) / 2, top = cy - (mouse ? 30 / 22 : 1) * h / 2 + (mouse ? 4 * h / 22 : 0);
    this.row(g, Math.round(Math.max(0, Math.min(f.w - gw, cx - gw / 2))), Math.round(top), keys, h, GREY);
    return out(c);
  }

  // Help strip: [capsule [button] caption]. The new strip keeps the original width when it can: the caption is squeezed
  // (to 75 % at most) when the key is wider than the button it replaces, else the strip grows.
  strip(img, spec, keys) {
    const { f, d } = pixels(img), W = f.w, H = f.h;
    const colOn = x => { for (let y = 0; y < H; y++) if (isWhite(d, (y * W + x) * 4)) return true; return false; };
    const runs = []; let s = -1;
    for (let x = 0; x <= W; x++) { const on = x < W && colOn(x); if (on && s < 0) s = x; if (!on && s >= 0) { runs.push([s, x - 1]); s = -1; } }
    const nb = spec.runs ?? 1; if (runs.length <= nb) throw new Error(`strip: ${runs.length} white runs`);
    let by0 = 1e9, by1 = -1;
    for (let y = 0; y < H; y++) for (let x = runs[0][0]; x <= runs[nb - 1][1]; x++) if (isWhite(d, (y * W + x) * 4)) { by0 = Math.min(by0, y); by1 = Math.max(by1, y); }
    const capX0 = runs[nb][0] - 3, capX1 = Math.min(W - 1, runs[runs.length - 1][1] + 3), capW = capX1 - capX0 + 1;
    const endW = Math.max(3, W - capX1 - 2), clean = Math.min(W - endW - 1, capX1 + 2);
    const mouse = keys.some(k => isMouse(k.code)), kh = Math.min(22, Math.max(14, Math.round((by1 - by0 + 5) / (mouse ? 30 / 22 : 1))));
    const kw = this.rowW(keys, kh, 2), x0 = Math.max(3, runs[0][0] - 1), gap = runs[nb][0] - runs[nb - 1][1] - 1;
    const room = W - endW - (x0 + kw + gap - 3);
    const sx = Math.min(1, Math.max(0.75, room / capW)), nW = Math.max(W, Math.ceil(x0 + kw + gap - 3 + capW * sx + endW));
    const c = canvas(nW, H), g = c.getContext('2d');
    g.drawImage(img.canvas, clean, 0, 1, H, endW, 0, nW - 2 * endW, H);
    g.drawImage(img.canvas, W - endW, 0, endW, H, nW - endW, 0, endW, H);
    g.save(); g.translate(endW, 0); g.scale(-1, 1); g.drawImage(img.canvas, W - endW, 0, endW, H, 0, 0, endW, H); g.restore();
    g.clearRect(x0 + kw + gap - 3, 0, Math.ceil(capW * sx), H);
    g.drawImage(img.canvas, capX0, 0, capW, H, x0 + kw + gap - 3, 0, capW * sx, H);
    const cy = (by0 + by1 + 1) / 2, ky = Math.round(cy - (mouse ? 30 / 22 : 1) * kh / 2 + (mouse ? 4 * kh / 22 : 0));
    this.row(g, x0, ky, keys, kh, GREY, 2);
    return out(c);
  }

  // "(+A)": the gold A circle (columns ax0..ax1, default 20-38) becomes the key; "(+" and ")" stay.
  tuika(img, spec, keys) {
    const { f } = pixels(img), a0 = spec.ax0 ?? 20, a1 = spec.ax1 ?? 38, mouse = keys.some(k => isMouse(k.code));
    const kh = mouse ? Math.round((f.h - 4) / (30 / 22)) : f.h - 4, kw = this.rowW(keys, kh);
    const W = a0 + 1 + kw + 1 + (f.w - a1), c = canvas(W, f.h), g = c.getContext('2d');
    g.drawImage(img.canvas, 0, 0, a0, f.h, 0, 0, a0, f.h);
    g.drawImage(img.canvas, a1, 0, f.w - a1, f.h, a0 + 1 + kw + 1, 0, f.w - a1, f.h);
    this.row(g, a0 + 1, mouse ? 1 + 4 * kh / 22 : 2, keys, kh, GREY);
    return out(c);
  }

  // Free composition on the original picture: steps run in order.
  //   { clear: [x0, y0, x1, y1], from: 'left' | 'right' | 'above' | 'below' }: the region is cleared and filled with the
  //     clean column (row) just outside it, stretched across (bars and panels are constant along that axis).
  //   { keys: [...], cx, cy, h, gap, pal }: keys centred at (cx, cy), key-cap height h.
  //   { arrow: dir, x, y, s } / { burst: [x, y] }: the gold motion marks of keyglyph.js.
  compose(img, spec) {
    const c = canvas(img.w, img.h), g = c.getContext('2d'); g.drawImage(img.canvas, 0, 0);
    for (const st of spec.steps) {
      if (st.clear) {
        const [x0, y0, x1, y1] = st.clear, w = x1 - x0 + 1, h = y1 - y0 + 1;
        g.clearRect(x0, y0, w, h); g.imageSmoothingEnabled = false;
        if (st.from === 'left') g.drawImage(img.canvas, x0 - 1, y0, 1, h, x0, y0, w, h);
        else if (st.from === 'right') g.drawImage(img.canvas, x1 + 1, y0, 1, h, x0, y0, w, h);
        else if (st.from === 'above') g.drawImage(img.canvas, x0, y0 - 1, w, 1, x0, y0, w, h);
        else if (st.from === 'below') g.drawImage(img.canvas, x0, y1 + 1, w, 1, x0, y0, w, h);
        g.imageSmoothingEnabled = true;
      } else if (st.keys) {
        const keys = st.keys.map(k => this.bind(k)), mouse = keys.some(k => isMouse(k.code)), h = st.h, gap = st.gap ?? 3;
        const kw = this.rowW(keys, h, gap), x = Math.round(st.cx - kw / 2), y = Math.round(st.cy - (mouse ? 30 / 22 : 1) * h / 2 + (mouse ? 4 * h / 22 : 0));
        this.row(g, x, y, keys, h, st.pal === 'teal' ? TEAL : GREY, gap);
      } else if (st.arrow) arrow(g, st.x, st.y, st.arrow, st.s ?? 1);
      else if (st.burst) burst(g, st.burst[0], st.burst[1]);
    }
    return out(c);
  }
}

// ---- PlayGuide panels (port of the UC1 Play tab's play/ui/pcguide.js) ----
// The fishing guides 0xA00041-0xA00044 and the tool guide 0xA00040 (window/status_en.aar, 132 px wide, a navy panel
// with a horizontal alpha ramp under a gold title and a white rule) are rebuilt for the PC fishing controls of
// hle/opua/fishing_pc.cpp (the Cruise "Simple input": hold LMB to charge the cast, release to throw; RMB hooks; hold LMB
// to reel; A / D lean, W raises the rod). Each keeps its own title strip, takes the panel of the Hold picture
// (0xA00041), draws the keys, and sets the captions with the game's own caption letters (CaptionFont), so a new caption
// such as "While Charging" reads in the pictures' face. img.sources[k] are the other pictures (spec.sources order).
// The NTSC-J Hold picture is 120 px wide: its new picture is 132 like the others.
const GUIDE_W = 132;
export const FISH_KEYS = {
  fishCast: { code: 'Mouse0', label: 'LMB' }, fishHook: { code: 'Mouse2', label: 'RMB' },
  fishLeanLeft: { code: 'KeyA', label: 'A' }, fishLeanRight: { code: 'KeyD', label: 'D' }, fishRaise: { code: 'KeyW', label: 'W' },
  shake: { code: 'Mouse2', label: 'RMB' },
};
// The row of the white rule under the title (>= 60 % of the row near-white and opaque), or 25.
function ruleRow(cv) {
  const d = cv.getContext('2d').getImageData(0, 0, cv.width, Math.min(cv.height, 40)).data;
  for (let y = 8; y < Math.min(cv.height, 40); y++) {
    let n = 0; for (let x = 0; x < cv.width; x++) { const i = (y * cv.width + x) * 4; if (d[i] > 200 && d[i + 1] > 200 && d[i + 2] > 200 && d[i + 3] > 200) n++; }
    if (n > cv.width * 0.6) return y;
  }
  return 25;
}
// Caption lines: [guide id, cap top (first white row), box height, text, letter fill spans when the automatic split
// fails (measured: the n, t and C of this face break into extra runs)]. The box starts 3
// rows above the cap top. Letter cells run to the midpoints of the gaps to their neighbours, word cells take 3 columns
// of outline either side (pcguide.js CaptionFont).
const CAPTION_LINES = [
  [0xa00041, 72, 15, 'Hold Button'], [0xa00042, 90, 17, 'While Shaking'], [0xa00042, 107, 14, 'Release A'],
  [0xa00043, 92, 15, 'Raise'], [0xa00044, 71, 15, 'Wind In'], [0xa00044, 147, 15, 'Rod Control', [[18, 27], [29, 35], [37, 46], [54, 63], [65, 72], [74, 83], [85, 90], [92, 99], [100, 107], [109, 112]]], [0xa00040, 88, 15, 'Shake'],
];
// The same on the NTSC-J disc (window/status/status.aar); ふる ... are the pictures' own captions.
const CAPTION_LINES_JP = [
  [0xa00041, 69, 17, '押さえる', [[29, 40], [44, 54], [59, 69], [75, 84]]], [0xa00042, 104, 17, 'Aボタンを放す'],
  [0xa00043, 91, 17, 'ふり上げる', [[31, 42], [47, 54], [60, 71], [75, 86], [90, 100]]], [0xa00044, 69, 15, 'まきとり'],
  [0xa00044, 144, 17, 'サオそうさ'], [0xa00040, 87, 17, 'ふる'],
];
const SPACE = 2;
// The caption ink alone, without the panel: neutral pixels (white fill, grey edge, black outline) stay; a navy pixel
// darkened toward black is the outline's soft edge over the panel (navy (0, 18, 128)), kept as black with that
// coverage; plain navy goes. Rows above the cap keep only the letters' own outline. The runtime replays this as op
// kind 2 (pc_pictures.cpp CaptionInk), so both must stay the same.
function inkLayer(cv, y0, h) {
  const W = cv.width, H = cv.height, d = cv.getContext('2d').getImageData(0, 0, W, H).data;
  const layer = document.createElement('canvas'); layer.width = W; layer.height = H;
  const lg = layer.getContext('2d'), out = lg.createImageData(W, H);
  const white = (x, y) => { if (x < 0 || x >= W || y < 0 || y >= H) return false; const i = (y * W + x) * 4; return d[i] > 215 && d[i + 1] > 215 && d[i + 2] > 215 && d[i + 3] > 200; };
  const ownOutline = (x, y) => { for (let yy = y + 1; yy <= y + 3; yy++) for (let xx = x - 1; xx <= x + 1; xx++) if (yy - y0 >= 3 && yy < y0 + h && white(xx, yy)) return true; return false; };
  for (let y = Math.max(0, y0); y < Math.min(H, y0 + h); y++) for (let x = 0; x < W; x++) {
    if (y - y0 < 3 && !ownOutline(x, y)) continue;
    const i = (y * W + x) * 4, r = d[i], g = d[i + 1], b = d[i + 2], a = d[i + 3];
    if (Math.abs(r - g) < 40 && Math.abs(g - b) < 40) { out.data.set([r, g, b, a], i); continue; }
    const cover = Math.max(0, Math.min(1, 1 - b / 128));
    if (cover > 0.12) out.data.set([0, 0, 0, Math.round(255 * cover * Math.min(1, a / 160 + 0.3))], i);
  }
  lg.putImageData(out, 0, 0);
  layer.__game = true; layer.__src = cv.__src; layer.__filter = [y0, h];
  return layer;
}
class CaptionFont {
  constructor(byId, lines) {
    this.lines = [];
    for (const [id, cap, h, text, spans] of lines) {
      const cv = byId(id); if (!cv) continue;
      const y0 = cap - 3, W = cv.width, d = cv.getContext('2d').getImageData(0, y0, W, h).data;
      const fill = x => { for (let y = 3; y < h - 1; y++) { const i = (y * W + x) * 4; if (d[i] > 215 && d[i + 1] > 215 && d[i + 2] > 215 && d[i + 3] > 200) return true; } return false; };
      const runs = []; let s = -1;
      for (let x = 0; x <= W; x++) { const on = x < W && fill(x); if (on && s < 0) s = x; if (!on && s >= 0) { runs.push([s, x - 1]); s = -1; } }
      const group = minGap => runs.reduce((a, r) => { const l = a[a.length - 1]; if (l && r[0] - l[1] - 1 < minGap) l[1] = r[1]; else a.push([...r]); return a; }, []);
      const words = text.split(' '), wr = group(4);
      const wordCells = wr.length === words.length ? wr.map(([a, b], i) => ({ word: words[i], x0: a - 3, x1: b + 3 })) : [];
      const chars = [...text].filter(c => c !== ' '), lr = spans ?? [group(1), group(2), runs].find(g => g.length === chars.length) ?? [];
      const letters = lr.length === chars.length ? lr.map(([a, b], i) => ({ ch: chars[i], x0: i ? Math.floor((lr[i - 1][1] + a) / 2) + 1 : a - 3, x1: i < lr.length - 1 ? Math.floor((b + lr[i + 1][0]) / 2) : b + 3 })) : [];
      this.lines.push({ layer: inkLayer(cv, y0, h), y0, h, text, wordCells, letters, runs: runs.length });
    }
  }
  report() { return this.lines.map(L => `${L.text}: words ${L.wordCells.length} letters ${L.letters.length} runs ${L.runs}`).join('; '); }
  cells(text) {
    const out = [];
    text.split(' ').forEach((word, wi) => {
      if (wi) out.push({ space: true });
      for (const L of this.lines) { const c = L.wordCells.find(k => k.word === word); if (c) { out.push({ L, c }); return; } }
      for (const L of this.lines) { const at = L.letters.map(k => k.ch).join('').indexOf(word); if (at >= 0) { for (const c of L.letters.slice(at, at + word.length)) out.push({ L, c }); return; } }
      for (const ch of word) { let hit = null; for (const L of this.lines) { const c = L.letters.find(k => k.ch === ch); if (c) { hit = { L, c }; break; } } if (!hit) { out.push({ missing: ch }); return; } out.push(hit); }
    });
    return out;
  }
  missing(text) { return this.cells(text).filter(c => c.missing).map(c => c.missing); }
  measure(text) { return this.cells(text).reduce((a, k) => a + (k.space ? SPACE : k.missing ? 0 : k.c.x1 - k.c.x0 + 1), 0); }
  // Draw with the cap tops at y (the box 3 rows above).
  draw(g, text, x, y) {
    for (const k of this.cells(text)) {
      if (k.space) { x += SPACE; continue; }
      if (k.missing) continue;
      const { L, c } = k, w = c.x1 - c.x0 + 1;
      g.drawImage(L.layer, c.x0, L.y0, w, L.h, x, y - 3, w, L.h); x += w;
    }
  }
}

PcArt.prototype.guide = function (img, spec) {
  const byId = id => (id === spec.id ? img.canvas : img.sources?.[spec.sources.indexOf(id)]) ?? null;
  const src = img.canvas, base = byId(0xa00041);
  if (!base) throw new Error('guide: no base picture 0xA00041');
  const cap = (this._cap ||= new CaptionFont(byId, spec.disc === 'jp' ? CAPTION_LINES_JP : CAPTION_LINES));
  const rows = spec.rows, top = ruleRow(src) + 2, btop = ruleRow(base) + 2;
  const rowH = r => (r.keys ? 33 : 0) + (r.cont ? 15 : 17) + 3;
  const H = top + 6 + rows.reduce((a, r) => a + rowH(r), 0) + 4;
  const c = document.createElement('canvas'); c.width = GUIDE_W; c.height = H; const g = c.getContext('2d');
  // Panel from the Hold picture: constant down a column (its alpha ramps across), so the top 4 rows, one clean row
  // (below the rule, above the button) stretched, and the bottom 6 rows.
  const ph = base.height - btop, et = 4, eb = 6, clean = 4;
  const strip = (sy, sh, dy, dh) => { if (dh > 0) g.drawImage(base, 0, btop + sy, base.width, sh, 0, dy, GUIDE_W, dh); };
  g.imageSmoothingEnabled = false;
  strip(0, et, top, et); strip(clean, 1, top + et, H - top - et - eb); strip(ph - eb, eb, H - eb, eb);
  g.imageSmoothingEnabled = true;
  // The picture's own title strip (gold word and rule).
  g.drawImage(src, 0, 0, src.width, top, Math.round((GUIDE_W - src.width) / 2), 0, src.width, top);
  let y = top + 6;
  const miss = [];
  for (const r of rows) {
    if (r.keys) {
      const ks = r.keys.map(k => FISH_KEYS[k]);
      const gap = r.arrow === 'leftright' ? 22 : 6, ws = ks.map(k => glyphW(g, k.code, k.label));
      const tail = r.arrow && r.arrow !== 'leftright' ? 16 : 0;
      let x = Math.round((GUIDE_W - (ws.reduce((a, b) => a + b, 0) + gap * (ws.length - 1))) / 2);
      ks.forEach((k, i) => {
        x += bindGlyph(g, x, y + 4, k.code, k.label, 22, GREY);
        if (i < ks.length - 1) { if (r.arrow === 'leftright') { arrow(g, x + gap / 2 - 5, y + 14, 'left', 0.8); arrow(g, x + gap / 2 + 5, y + 14, 'right', 0.8); } x += gap; }
      });
      if (tail && r.arrow === 'click') burst(g, x + 2, y + 2);
      else if (tail) arrow(g, x + 10, y + 14, r.arrow, 0.9);
      y += 33;
    }
    if (r.cont) y -= 6;
    miss.push(...cap.missing(r.caption));
    cap.draw(g, r.caption, Math.round((GUIDE_W - cap.measure(r.caption)) / 2), y + 1);
    y += (r.cont ? 15 : 17) + 3;
  }
  if (miss.length) throw new Error(`guide: caption letters missing: ${miss.join('')} (${cap.report()})`);
  return out(c);
};

// A white plus with a black outline, as in the Z+A strip.
function plusSign(g, x, y, h) {
  const s = Math.round(h * 0.5), cx = x + s / 2 + 1, cy = y + h / 2;
  g.save(); g.lineCap = 'round';
  for (const [lw, col] of [[Math.max(4, h * 0.3), '#000'], [Math.max(2, h * 0.14), '#fff']]) {
    g.beginPath(); g.moveTo(cx - s / 2, cy); g.lineTo(cx + s / 2, cy); g.moveTo(cx, cy - s / 2); g.lineTo(cx, cy + s / 2); g.lineWidth = lw; g.strokeStyle = col; g.stroke();
  }
  g.restore();
}
