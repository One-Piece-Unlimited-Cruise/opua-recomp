// Keyboard and mouse glyphs for the Play tab's PC button art (Play only, not in the game): the fishing PlayGuide pictures
// (play/ui/pcguide.js) and every other picture that shows a Wii Remote / Nunchuk button (play/ui/pcart.js).
// The glyphs follow the game's button art: a white body shaded to a darker low edge, a near-black outline, the label in
// ink, a soft drop shadow. Two palettes: TEAL (the PlayGuide and tutorial-reminder pictures, whose panel is teal: the
// colours were sampled from the fishing pictures, white 246 to light grey 213 with an outline of (0, 11, 8)) and GREY
// (the menu help strips, the window prompt and the check bubbles, whose buttons are white to mid grey with a black
// outline). Sizes scale from the 22-px key cap of the fishing pictures (k = h / 22); at h = 22 the output is that one.
export const TEAL = { top: '#ffffff', mid: '#e4ebea', low: '#a9cfc7', ink: '#0b1a18', shadow: 'rgba(0, 30, 26, 0.55)', face: '#eef4f3', line: 1.6 };
export const GREY = { top: '#ffffff', mid: '#eceeee', low: '#aeb3b4', ink: '#000000', shadow: 'rgba(0, 0, 0, 0.5)', face: '#f2f4f4', line: 2 };
const GOLD_TOP = '#fff27a', GOLD_LOW = '#f2a400', GOLD_EDGE = '#3d2600';

export const rr = (g, x, y, w, h, r) => { g.beginPath(); g.moveTo(x + r, y); g.arcTo(x + w, y, x + w, y + h, r); g.arcTo(x + w, y + h, x, y + h, r); g.arcTo(x, y + h, x, y, r); g.arcTo(x, y, x + w, y, r); g.closePath(); };
const withShadow = (g, pal, k, fn) => { g.save(); g.shadowColor = pal.shadow; g.shadowBlur = 3 * k; g.shadowOffsetX = k; g.shadowOffsetY = 2 * k; fn(); g.restore(); };
const bodyFill = (g, pal, y, h) => { const gr = g.createLinearGradient(0, y, 0, y + h); gr.addColorStop(0, pal.top); gr.addColorStop(0.45, pal.mid); gr.addColorStop(1, pal.low); return gr; };
const goldFill = (g, y0, y1) => { const gr = g.createLinearGradient(0, y0, 0, y1); gr.addColorStop(0, GOLD_TOP); gr.addColorStop(1, GOLD_LOW); return gr; };

// A gold arrow with a dark edge (the game's motion arrows): dir 'up' / 'down' / 'left' / 'right', centred at (x, y).
export function arrow(g, x, y, dir, s = 1) {
  const rot = { up: 0, right: Math.PI / 2, down: Math.PI, left: -Math.PI / 2 }[dir];
  g.save(); g.translate(x, y); g.rotate(rot); g.scale(s, s);
  const p = () => { g.beginPath(); g.moveTo(0, -8); g.lineTo(7, 0); g.lineTo(3, 0); g.lineTo(3, 7); g.lineTo(-3, 7); g.lineTo(-3, 0); g.lineTo(-7, 0); g.closePath(); };
  withShadow(g, TEAL, 1, () => { p(); g.fillStyle = goldFill(g, -8, 7); g.fill(); });
  p(); g.lineJoin = 'round'; g.lineWidth = 1.6; g.strokeStyle = GOLD_EDGE; g.stroke();
  g.restore();
}
// Three gold strokes fanning out from (x, y): a quick press.
export function burst(g, x, y) {
  g.save(); g.lineCap = 'round';
  for (const [a, l] of [[-0.9, 5], [-0.2, 6], [0.5, 5]]) {
    const x0 = x + Math.cos(a) * 3, y0 = y + Math.sin(a) * 3, x1 = x + Math.cos(a) * (3 + l), y1 = y + Math.sin(a) * (3 + l);
    g.beginPath(); g.moveTo(x0, y0); g.lineTo(x1, y1); g.lineWidth = 4.5; g.strokeStyle = GOLD_EDGE; g.stroke(); g.lineWidth = 2.5; g.strokeStyle = GOLD_TOP; g.stroke();
  }
  g.restore();
}

const capFont = (label, k) => `bold ${Math.round((label.length > 2 ? 10 : 12) * k)}px sans-serif`;
// Width of a key cap of height h for a label.
export function keycapW(g, label, h = 22) { const k = h / 22; g.font = capFont(label, k); return Math.max(h, Math.ceil(g.measureText(label).width) + Math.round(12 * k)); }
// A key cap: shaded body, dark outline, a lighter top face, the label in ink. Returns its width.
export function keycap(g, x, y, label, h = 22, pal = TEAL) {
  const k = h / 22, w = keycapW(g, label, h);
  g.font = capFont(label, k);
  withShadow(g, pal, k, () => { rr(g, x, y, w, h, 5 * k); g.fillStyle = bodyFill(g, pal, y, h); g.fill(); });
  rr(g, x + 2.5 * k, y + 2 * k, w - 5 * k, h - 7 * k, 3.5 * k); const top = g.createLinearGradient(0, y + 2 * k, 0, y + h - 5 * k); top.addColorStop(0, '#ffffff'); top.addColorStop(1, pal.face); g.fillStyle = top; g.fill();
  rr(g, x, y, w, h, 5 * k); g.lineWidth = pal.line * k; g.strokeStyle = pal.ink; g.stroke();
  g.fillStyle = pal.ink; g.textAlign = 'center'; g.textBaseline = 'middle'; g.fillText(label, x + w / 2, y + (h - 5 * k) / 2 + 2 * k);
  return w;
}
// A mouse seen from above, the bound button in gold; 22 × 30 at k = 1. Returns its width.
export function mouse(g, x, y, button, k = 1, pal = TEAL) {
  const w = 22 * k, h = 30 * k, split = 12 * k, body = () => rr(g, x, y, w, h, 10 * k);
  withShadow(g, pal, k, () => { body(); g.fillStyle = bodyFill(g, pal, y, h); g.fill(); });
  g.save(); body(); g.clip();
  if (button === 'L' || button === 'R') { g.fillStyle = goldFill(g, y, y + split); g.fillRect(button === 'L' ? x : x + w / 2, y, w / 2, split); }
  if (button === 'M') { g.fillStyle = goldFill(g, y + 2 * k, y + 9 * k); g.fillRect(x + w / 2 - 2 * k, y + 2 * k, 4 * k, 7 * k); }
  // the white sheen down the left side
  g.globalAlpha = 0.5; g.fillStyle = '#fff'; g.beginPath(); g.ellipse(x + 6 * k, y + h * 0.62, 2.5 * k, 8 * k, 0, 0, Math.PI * 2); g.fill();
  g.restore();
  body(); g.lineWidth = pal.line * k; g.strokeStyle = pal.ink; g.stroke();
  g.beginPath(); g.moveTo(x + k, y + split); g.lineTo(x + w - k, y + split); g.moveTo(x + w / 2, y); g.lineTo(x + w / 2, y + split); g.lineWidth = 1.2 * k; g.stroke();
  return w;
}
const MOUSE_BUTTON = code => { const m = /^Mouse(\d)$/.exec(code ?? ''); return m ? ['L', 'M', 'R'][+m[1]] ?? 'L' : null; };
// The glyph for a bound key code at key-cap height h (a mouse is 30/22 of h tall and starts 4/22 h higher); its width.
export function bindGlyph(g, x, y, code, label, h = 22, pal = TEAL) {
  const b = MOUSE_BUTTON(code), k = h / 22;
  if (b) return mouse(g, x, y - 4 * k, b, k, pal);
  return keycap(g, x, y, label, h, pal);
}
export const glyphW = (g, code, label, h = 22) => (MOUSE_BUTTON(code) ? 22 * (h / 22) : keycapW(g, label, h));
export const isMouse = code => !!MOUSE_BUTTON(code);
