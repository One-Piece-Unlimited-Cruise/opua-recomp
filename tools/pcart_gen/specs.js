// OPUA (RIPEAF) pictures that show a Wii Remote / Nunchuk button, and the recipe that redraws each with the PC key
// (pcart_opua.js). Ids: an ALTX atlas entry id (the frame), or the fileId of a standalone ALIG (role 0x42). `arc` is the
// pack the generator reads the picture from (the same picture is also inside the before_load_*.aar bundles). Keys name
// actions of pcart_opua.js KEYS (wiimote_opua.cpp kBindings). Contexts: in menus A = interact (E), B = back (Esc),
// C = dodge (Shift: "in menus Shift is C"), Z = lockOn (MMB), − = minus (X), + = menu (Tab); in the field A = attack
// (LMB), B = jump (Space), C = dodge (Shift), Z = lockOn (MMB), 1 = look (V), − = charSelect (C), + = pause (Esc), a
// Remote shake = shake (RMB); check bubbles and other "press A here" prompts = interact (E). Vault: entities/button-art.
const US_SPECS = [
  // Window A prompt (blinking pair; the second frame is the same button 3 px lower: a press).
  { arc: 'window/common/common_en.aar', id: 0xa00080, kind: 'icon', keys: ['interact'], menu: true, note: 'window A prompt' },
  { arc: 'window/common/common_en.aar', id: 0xa00081, kind: 'icon', keys: ['interact'], menu: true, pressed: true, note: 'window A prompt (pressed)' },
  { arc: 'menu/saveload/saveload.aar', id: 0x42a20400, kind: 'icon', keys: ['interact'], menu: true, note: 'save/load A prompt as_off' },
  { arc: 'menu/saveload/saveload.aar', id: 0x42a20401, kind: 'icon', keys: ['interact'], menu: true, pressed: true, note: 'save/load A prompt as_on' },
  { arc: 'menu/title_book/title_book_spr_en.aar', id: 0x42a23000, kind: 'icon', keys: ['interact'], menu: true, note: 'title book A prompt as_off' },
  { arc: 'menu/title_book/title_book_spr_en.aar', id: 0x42a23001, kind: 'icon', keys: ['interact'], menu: true, pressed: true, note: 'title book A prompt as_on' },
  { arc: 'menu/fight_mode/setting_en.aar', id: 0x42a20000, kind: 'icon', keys: ['interact'], menu: true, note: 'versus settings A prompt as_off' },
  { arc: 'menu/fight_mode/setting_en.aar', id: 0x42a20001, kind: 'icon', keys: ['interact'], menu: true, pressed: true, note: 'versus settings A prompt as_on' },
  // Title: "PRESS (A)".
  { arc: 'menu/title_com_tex_en.aar', id: 0xa14200, kind: 'circle', menu: true, keys: ['interact'], xmin: 80, xmax: 124, note: 'title PRESS (A)' },
  // Orb window: "(A) Orb Activated!!" bars (the dimmed ones have a light grey circle).
  { arc: 'window/orb/orb_en.aar', id: 0xa00238, kind: 'circle', keys: ['interact'], xmax: 50, note: '(A) Orb Activated!!' },
  { arc: 'window/orb/orb_en.aar', id: 0xa00239, kind: 'circle', keys: ['interact'], xmax: 50, white: 140, note: '(A) Orb Activated!! dimmed' },
  { arc: 'window/orb/orb_en.aar', id: 0xa0023a, kind: 'circle', keys: ['interact'], xmin: 16, xmax: 52, ymin: 8, ymax: 47, white: 95, note: "(A) Can't Use" },
  // Status / move list command row (pause menu), Break Shot window.
  { arc: 'window/status_en.aar', id: 0xa00029, kind: 'icon', keys: ['attack'], note: 'command A' },
  // 0xA0002A (C) appears only in Break Shot rows 7 "C + A" and 8 "C + shake" (WindowStatus::SetCommandIcons 800bdb4c). In the
  // field Shift never sends a plain C (tap = A + B, hold = the C double tap that dashes); the scheme does those two
  // moves with Q and R. So 0xA0002A becomes Q, the never-loaded Break Shot frame 0xA009E9 ("Barrage!") becomes R, and
  // pc_pictures.cpp shows rows 7 / 8 as that one key. shrink: the frame's rect takes the key's size.
  { arc: 'window/status_en.aar', id: 0xa0002a, kind: 'icon', keys: ['skill1'], fh: 21, shrink: true, note: 'command C (row 7: Q)' },
  { arc: 'window/status_en.aar', id: 0xa0002c, kind: 'icon', keys: ['shake'], fh: 26, note: 'command Remote shake' },
  { arc: 'window/status_en.aar', id: 0xa00037, kind: 'tuika', keys: ['attack'], ax0: 19, ax1: 38, note: '(+A)' },
  { arc: 'window/breakshot_en.aar', id: 0xa009e4, kind: 'icon', keys: ['attack'], note: 'Break Shot A' },
  { arc: 'window/breakshot_en.aar', id: 0xa009e6, kind: 'icon', keys: ['shake'], fh: 23, note: 'Break Shot Remote shake' },
  { arc: 'window/breakshot_en.aar', id: 0xa009e9, kind: 'icon', keys: ['skill2'], fh: 21, shrink: true, note: 'row 8 key R (frame unused by the game)' },
  // PlayGuide panels (WindowPlayGuide::ShowGuide 800c9e3c), rebuilt for the PC fishing controls of
  // hle/opua/fishing_pc.cpp (the Cruise Simple input; fishing owns the keys while the rod is out) like the UC1 Play
  // tab's pcguide.js: 0 "Shake" is the tool guide (dig / net: RMB shakes), 1-4 the fishing guides. Sources: the other
  // guide pictures (the Hold panel, the caption letters).
  { arc: 'window/status_en.aar', id: 0xa00040, kind: 'guide', shrink: true, sources: [0xa00040, 0xa00041, 0xa00042, 0xa00043, 0xa00044], note: 'tool guide: Shake', rows: [
    { keys: ['shake'], arrow: 'click', caption: 'Shake' }] },
  { arc: 'window/status_en.aar', id: 0xa00041, kind: 'guide', shrink: true, sources: [0xa00040, 0xa00041, 0xa00042, 0xa00043, 0xa00044], note: 'fishing: Hold Button', rows: [
    { keys: ['fishCast'], caption: 'Hold Button' }] },
  { arc: 'window/status_en.aar', id: 0xa00042, kind: 'guide', shrink: true, sources: [0xa00040, 0xa00041, 0xa00042, 0xa00043, 0xa00044], note: 'fishing: Release Button While Charging', rows: [
    { keys: ['fishCast'], arrow: 'up', caption: 'Release Button' }, { caption: 'While Charging', cont: true }] },
  { arc: 'window/status_en.aar', id: 0xa00043, kind: 'guide', shrink: true, sources: [0xa00040, 0xa00041, 0xa00042, 0xa00043, 0xa00044], note: 'fishing: Raise (hook)', rows: [
    { keys: ['fishHook'], arrow: 'click', caption: 'Raise' }] },
  { arc: 'window/status_en.aar', id: 0xa00044, kind: 'guide', shrink: true, sources: [0xa00040, 0xa00041, 0xa00042, 0xa00043, 0xa00044], note: 'fishing: Wind In / Rod Control / Raise', rows: [
    { keys: ['fishCast'], caption: 'Wind In' }, { keys: ['fishLeanLeft', 'fishLeanRight'], arrow: 'leftright', caption: 'Rod Control' },
    { keys: ['fishRaise'], arrow: 'up', caption: 'Raise' }] },
  // Field check bubbles ("EXIT" 0xA00047 and "Fishing!" 0xA00048 carry no button).
  { arc: 'window/status_en.aar', id: 0xa00045, kind: 'circle', keys: ['interact'], xmax: 40, note: '(A) CAMP!' },
  { arc: 'window/status_en.aar', id: 0xa00046, kind: 'circle', keys: ['interact'], xmax: 40, note: '(A) Check!' },
  // Fishing window + button.
  { arc: 'window/fishing/fishing_en.aar', id: 0xa00715, kind: 'icon', keys: ['menu'], note: 'fishing + button' },
  // Tutorial window icons (1, 2, A, B, C, −, +, Control Stick, Z; WindowTutorial pages: 1 C C dash, 3 A + B dodge,
  // 4 −, 5 1, 6 Z, 7 / 8 +). 2 (0xA006A1) has no key in the scheme and is never loaded: kept. Page 1's second C icon is
  // hidden at run time (pc_pictures.cpp): the PC dash is one held Shift.
  { arc: 'window/tutorial/tutorial.aar', id: 0xa006a0, kind: 'icon', keys: ['look'], box: true, kh: 26, note: 'tutorial 1' },
  { arc: 'window/tutorial/tutorial.aar', id: 0xa006a2, kind: 'icon', keys: ['attack'], box: true, kh: 26, note: 'tutorial A' },
  { arc: 'window/tutorial/tutorial.aar', id: 0xa006a3, kind: 'icon', keys: ['jump'], box: true, kh: 26, note: 'tutorial B' },
  { arc: 'window/tutorial/tutorial.aar', id: 0xa006a4, kind: 'icon', keys: ['dodge'], box: true, kh: 26, note: 'tutorial C' },
  { arc: 'window/tutorial/tutorial.aar', id: 0xa006a5, kind: 'icon', keys: ['charSelect'], box: true, kh: 26, note: 'tutorial −' },
  { arc: 'window/tutorial/tutorial.aar', id: 0xa006a6, kind: 'icon', keys: ['pause'], box: true, kh: 26, note: 'tutorial +' },
  { arc: 'window/tutorial/tutorial.aar', id: 0xa006a7, kind: 'icon', keys: ['move'], box: true, kh: 26, note: 'tutorial Control Stick' },
  { arc: 'window/tutorial/tutorial.aar', id: 0xa006a8, kind: 'icon', keys: ['lockOn'], box: true, kh: 26, note: 'tutorial Z' },
  // Camp menu help strips.
  { arc: 'window/camp/camp_en.aar', id: 0xa001cd, kind: 'strip', keys: ['look'], note: '(1) 背景表示' },
  { arc: 'window/camp/camp_en.aar', id: 0xa001ce, kind: 'strip', keys: ['move'], note: 'Stick Turn' },
  { arc: 'window/camp/camp_en.aar', id: 0xa001cf, kind: 'strip', keys: ['dodge'], note: 'C Zoom-in' },
  { arc: 'window/camp/camp_en.aar', id: 0xa001d0, kind: 'strip', keys: ['dpad'], note: 'D-pad Switch' },
  { arc: 'window/camp/camp_en.aar', id: 0xa001d1, kind: 'strip', keys: ['interact'], note: 'A Change Display' },
  { arc: 'window/camp/camp_en.aar', id: 0xa001d2, kind: 'strip', keys: ['dodge'], note: 'C Underwater' },
  { arc: 'window/camp/camp_en.aar', id: 0xa001d3, kind: 'strip', keys: ['dodge'], note: 'C On Land' },
  { arc: 'window/camp/camp_en.aar', id: 0xa001d4, kind: 'strip', keys: ['dodge'], note: 'C Arrange' },
  { arc: 'window/camp/camp_en.aar', id: 0xa001d5, kind: 'strip', keys: ['dodge'], note: 'C Check Materials' },
  { arc: 'window/camp/camp_en.aar', id: 0xa001d6, kind: 'strip', keys: ['dodge'], note: 'C Style' },
  { arc: 'window/camp/camp_en.aar', id: 0xa001d7, kind: 'strip', keys: ['lockOn'], note: 'Z Zoom-out' },
  // Pause menu help strips.
  { arc: 'window/pausemenu_en.aar', id: 0xa000e5, kind: 'strip', keys: ['dodge'], note: 'C 非表示' },
  { arc: 'window/pausemenu_en.aar', id: 0xa000e6, kind: 'strip', keys: ['dodge'], note: 'C Change Display' },
  { arc: 'window/pausemenu_en.aar', id: 0xa000e7, kind: 'strip', keys: ['lockOn'], note: 'Z 表示切替' },
  { arc: 'window/pausemenu_en.aar', id: 0xa000e8, kind: 'strip', keys: ['lockOn'], note: 'Z 前の地図' },
  { arc: 'window/pausemenu_en.aar', id: 0xa000e9, kind: 'strip', keys: ['dodge'], note: 'C 次の地図' },
  { arc: 'window/pausemenu_en.aar', id: 0xa000ea, kind: 'strip', keys: ['dodge'], note: 'C Arrange' },
  { arc: 'window/pausemenu_en.aar', id: 0xa000eb, kind: 'strip', keys: ['dodge'], note: 'C 新着順' },
  { arc: 'window/pausemenu_en.aar', id: 0xa000ec, kind: 'strip', keys: ['minus'], note: '− Drop' },
  { arc: 'window/pausemenu_en.aar', id: 0xa000ed, kind: 'strip', keys: ['dodge'], note: 'C 種類順' },
  { arc: 'window/pausemenu_en.aar', id: 0xa000ee, kind: 'strip', keys: ['dodge'], note: 'C 習得済み条件' },
  { arc: 'window/pausemenu_en.aar', id: 0xa000ef, kind: 'strip', keys: ['back'], note: 'B 閉じる' },
  { arc: 'window/pausemenu_en.aar', id: 0xa000f0, kind: 'strip', keys: ['lockOn', '+', 'interact'], runs: 3, note: 'Z+A Select All' },
  // Character select (crew): "Z Strength List" sits inside a bar.
  { arc: 'window/charasel/charasel_en.aar', id: 0xa00131, kind: 'compose', note: 'Z Strength List', steps: [
    { clear: [62, 6, 87, 26], from: 'left' }, { keys: ['lockOn'], cx: 75, cy: 16, h: 17 }] },
  // Versus character select strips (standalone ALIGs).
  { arc: 'menu/fight_mode/chrsel_en.aar', id: 0x42a20163, kind: 'strip', keys: ['dodge'], note: 'C Change' },
  { arc: 'menu/fight_mode/chrsel_en.aar', id: 0x42a20164, kind: 'strip', keys: ['lockOn'], note: 'Z Style' },
  { arc: 'menu/fight_mode/chrsel_en.aar', id: 0x42a20165, kind: 'strip', keys: ['menu'], note: '+ Choose Team' },
];

// The NTSC-J disc RIPJAF: the same picture ids, in packs without the "_en" (window/status_en.aar is
// window/status/status.aar there). The recipes find the button in the picture, so they work on the Japanese pictures
// too; only the PlayGuide captions are other words (the letters of pcart_opua.js CAPTION_LINES_JP).
const jpArc = arc => (/^window\/[a-z]+_en\.aar$/.test(arc) ? arc.replace(/([a-z]+)_en\.aar$/, '$1/$1.aar') : arc.replace('_en.aar', '.aar'));
const JP_ROWS = {
  0xa00040: [{ keys: ['shake'], arrow: 'click', caption: 'ふる' }],
  0xa00041: [{ keys: ['fishCast'], caption: '押さえる' }],
  0xa00042: [{ keys: ['fishCast'], arrow: 'up', caption: 'ボタンを放す' }],
  0xa00043: [{ keys: ['fishHook'], arrow: 'click', caption: 'ふり上げる' }],
  0xa00044: [{ keys: ['fishCast'], caption: 'まきとり' }, { keys: ['fishLeanLeft', 'fishLeanRight'], arrow: 'leftright', caption: 'サオそうさ' },
    { keys: ['fishRaise'], arrow: 'up', caption: 'ふり上げる' }],
};
// disc: 'us' | 'jp'. The generator drops a JP entry whose disc picture is the US one (serve.mjs /atlas.json "same").
export const SPECS = [
  ...US_SPECS.map(s => ({ ...s, disc: 'us' })),
  ...US_SPECS.map(s => ({ ...s, disc: 'jp', arc: jpArc(s.arc), ...(JP_ROWS[s.id] ? { rows: JP_ROWS[s.id] } : {}) })),
];
export const US_COUNT = US_SPECS.length;
