// Stands in for keyglyph.js while the generator runs (serve.mjs): instead of drawing a key it records the place where the
// recompilation draws the button that is bound at the time (runtime/src/button_icons.cpp). Every place has a fixed width,
// so a picture keeps its size whatever is bound. The marks (gold arrow, press strokes) are drawn as in the original.
import * as real from './keyglyph.js?real';
export const { TEAL, GREY, rr, arrow, burst } = real;
export const slots = { list: null, ratio: 1.45, cover: false };  // cover: the game's button is still under the place
// The four move keys beside each other need more room; two D-pad directions as well.
const units = label => (label === 'move' ? 2.3 : label === 'dpad' ? 2.6 : label === 'dpadLR' ? 2.2 : slots.ratio);
export const keycapW = (g, label, h = 22) => Math.round(h * units(label));
export function bindGlyph(g, x, y, code, label, h = 22, pal = TEAL) {
  const w = keycapW(g, label, h), m = g.getTransform();
  slots.list?.push({ name: label, x: x + m.e, y: y + m.f, w, h, teal: pal === TEAL, cover: slots.cover });
  return w;
}
export const glyphW = (g, code, label, h = 22) => keycapW(g, label, h);
export const isMouse = () => false;
