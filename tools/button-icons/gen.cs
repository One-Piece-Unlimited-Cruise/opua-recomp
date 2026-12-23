#:package System.Drawing.Common@9.0.0
#:property TargetFramework=net11.0
#:property NoWarn=CA1416
// Draws the button icons of the recompilation: every key of a QWERTY / QWERTZ keyboard, the mouse, and the Xbox,
// PlayStation, GameCube, Switch and Steam controllers.
//   dotnet run gen.cs -- unlimited|shadow ../../runtime/src/button_icons.inc [<preview folder>]     (from tools/button-icons, on Windows)
// Writes one sheet as a PNG in a C++ array with a table of names and places.
// Styles:
//   unlimited  One Piece Unlimited Cruise / Adventure, as the first PC pictures (the Play app's keyglyph.js): a white body
//              shaded to a darker low edge, a near-black outline, the label in ink, the part to use in gold, a soft shadow.
//              Twice: plain names for the grey menu strips and prompts, "teal ..." for the teal tutorial and guide panels.
//   shadow     Lost in Shadow, as tools/pc_prompts/icons.py: flat light grey, a light rim on top, a dark side below, thin
//              dark grey labels, the part to use in a darker grey.
// Shapes are given in units where a key cap is 54 high. Nothing here comes from a game or a controller maker's artwork; no
// logos: those buttons carry words. Names follow SDL, so the runtime can look them up (runtime/src/button_icons.cpp):
//   Char <code point>, Key <scancode name>, Mouse Left, Wheel Up ..., <family> <SDL button or axis>
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Drawing.Text;
using System.Text;

const float Scale = 1.25f;   // pixels per unit: a key cap is 67 pixels high in the sheet
const int Margin = 8;        // units around a shape for its outline and shadow
bool shadow = args[0] == "shadow";
bool teal = false;
var icons = new List<(string Name, float W, float H, Action<Graphics> Draw)>();
Color Rgb(int v, int a = 255) => Color.FromArgb(a, v >> 16, (v >> 8) & 255, v & 255);
Color Ink() => shadow ? Rgb(0x464646) : teal ? Rgb(0x0B1A18) : Rgb(0x000000);
Color Edge() => shadow ? Rgb(0x4E4E4E) : Ink();
float LineWidth() => shadow ? 2.3f : teal ? 3.9f : 4.9f;
void Add(string name, float w, float h, Action<Graphics> draw) => icons.Add((name, w, h, draw));

// ---------------------------------------------------------------- shapes
GraphicsPath Round(float x, float y, float w, float h, float r) {
    var p = new GraphicsPath(); float d = Math.Min(2 * r, Math.Min(w, h));
    p.AddArc(x, y, d, d, 180, 90); p.AddArc(x + w - d, y, d, d, 270, 90); p.AddArc(x + w - d, y + h - d, d, d, 0, 90); p.AddArc(x, y + h - d, d, d, 90, 90); p.CloseFigure(); return p;
}
GraphicsPath Circle(float cx, float cy, float r) { var p = new GraphicsPath(); p.AddEllipse(cx - r, cy - r, 2 * r, 2 * r); return p; }
PointF[] Points(float[] xy) => Enumerable.Range(0, xy.Length / 2).Select(i => new PointF(xy[2 * i], xy[2 * i + 1])).ToArray();
GraphicsPath Poly(params float[] xy) { var p = new GraphicsPath(); p.AddPolygon(Points(xy)); return p; }
GraphicsPath Curve(params float[] xy) { var p = new GraphicsPath(); p.AddClosedCurve(Points(xy), 0.55f); return p; }
GraphicsPath Segments(params float[][] lines) { var p = new GraphicsPath(); foreach (var l in lines) { p.StartFigure(); p.AddLines(Points(l)); } return p; }
GraphicsPath Stroke(GraphicsPath p, float w) { var q = (GraphicsPath)p.Clone(); using var pen = new Pen(Color.Black, w) { StartCap = LineCap.Round, EndCap = LineCap.Round, LineJoin = LineJoin.Round }; q.Widen(pen); q.FillMode = FillMode.Winding; return q; }
GraphicsPath Turned(GraphicsPath p, string dir, float cx, float cy) { var m = new Matrix(); m.Translate(cx, cy); m.Rotate(dir switch { "right" => 90, "down" => 180, "left" => 270, _ => 0 }); p.Transform(m); return p; }
GraphicsPath Arrow(string dir, float cx, float cy, float s) => Turned(Poly(0, -s, s, 0, s * 0.38f, 0, s * 0.38f, s, -s * 0.38f, s, -s * 0.38f, 0, -s, 0), dir, cx, cy);
GraphicsPath Tri(string dir, float cx, float cy, float s) => Turned(Poly(0, -s * 0.8f, s, s * 0.7f, -s, s * 0.7f), dir, cx, cy);
GraphicsPath PlusShape(float a, float w) => Poly(32 - w, 32 - a, 32 + w, 32 - a, 32 + w, 32 - w, 32 + a, 32 - w, 32 + a, 32 + w, 32 + w, 32 + w, 32 + w, 32 + a, 32 - w, 32 + a, 32 - w, 32 + w, 32 - a, 32 + w, 32 - a, 32 - w, 32 - w, 32 - w);
GraphicsPath Moved(GraphicsPath p, float dx, float dy) { var q = (GraphicsPath)p.Clone(); var m = new Matrix(); m.Translate(dx, dy); q.Transform(m); return q; }

// ---------------------------------------------------------------- the style
void Fill(Graphics g, GraphicsPath p, Color c) { using var b = new SolidBrush(c); g.FillPath(b, p); }
void Line(Graphics g, GraphicsPath p, Color c, float w) { using var pen = new Pen(c, w) { LineJoin = LineJoin.Round }; g.DrawPath(pen, p); }
void Vertical(Graphics g, GraphicsPath p, params (float At, Color C)[] stops) {
    var b = p.GetBounds(); b.Inflate(1, 1);
    using var brush = new LinearGradientBrush(b, Color.White, Color.White, LinearGradientMode.Vertical) { InterpolationColors = new ColorBlend { Colors = stops.Select(s => s.C).ToArray(), Positions = stops.Select(s => s.At).ToArray() } };
    g.FillPath(brush, p);
}
void Clipped(Graphics g, GraphicsPath clip, Action draw) { var s = g.Save(); g.SetClip(clip, CombineMode.Intersect); draw(); g.Restore(s); }
// A button: shadow or side, body, light, outline.
void Body(Graphics g, GraphicsPath p) {
    if (shadow) {
        var side = Moved(p, 0, 5); Fill(g, side, Rgb(0x6C6C6C)); Line(g, side, Edge(), LineWidth());
        Vertical(g, p, (0, Rgb(0xD6D6D6)), (0.2f, Rgb(0xCCCCCC)), (0.75f, Rgb(0xCCCCCC)), (1, Rgb(0xAEAEAE)));
        Clipped(g, p, () => { using var rim = new Region(p); rim.Exclude(Moved(p, 0, 4.5f)); using var b = new SolidBrush(Rgb(0xE8E8E8)); g.FillRegion(b, rim); });
        Line(g, p, Edge(), LineWidth()); return;
    }
    for (int i = 6; i >= 1; i--) Line(g, Moved(p, 2.4f, 4.9f), teal ? Rgb(0x001E1A, 14) : Rgb(0, 13), i * 2.3f);
    Fill(g, Moved(p, 2.4f, 4.9f), teal ? Rgb(0x001E1A, 90) : Rgb(0, 80));
    Vertical(g, p, (0, Color.White), (0.45f, teal ? Rgb(0xE4EBEA) : Rgb(0xECEEEE)), (1, teal ? Rgb(0xA9CFC7) : Rgb(0xAEB3B4)));
    // The sheen: the upper part of the shape, a little smaller, nearly white.
    var b2 = p.GetBounds(); var top = (GraphicsPath)p.Clone(); var m = new Matrix(); float sx = Math.Max(0.1f, 1 - 12 / b2.Width), sy = Math.Max(0.1f, 1 - 17 / b2.Height);
    m.Translate(b2.X + b2.Width / 2, b2.Y + 5); m.Scale(sx, sy); m.Translate(-(b2.X + b2.Width / 2), -b2.Y); top.Transform(m);
    Vertical(g, top, (0, Color.White), (1, teal ? Rgb(0xEEF4F3) : Rgb(0xF2F4F4)));
    Line(g, p, Edge(), LineWidth());
}
// The part to press or push: gold, or darker grey. Clipped to its button.
void Mark(Graphics g, GraphicsPath p) {
    if (shadow) Fill(g, p, Rgb(0x484848)); else Vertical(g, p, (0, Rgb(0xFFF27A)), (1, Rgb(0xF2A400)));
}
void MarkShape(Graphics g, GraphicsPath p) { if (!shadow) Line(g, p, Rgb(0x3D2600), 5); Mark(g, p); }   // on its own, outlined
void Symbol(Graphics g, GraphicsPath p, Color? c = null) => Fill(g, p, shadow || c == null ? Ink() : c.Value);

using var sheetFonts = new InstalledFontCollection();
var family = sheetFonts.Families.First(f => f.Name == (shadow ? "Bahnschrift SemiBold" : "Arial"));
int style = shadow ? (int)FontStyle.Regular : (int)FontStyle.Bold;
GraphicsPath Raw(string s) { var p = new GraphicsPath(FillMode.Winding); p.AddString(s, family, style, 100, new PointF(0, 0), StringFormat.GenericTypographic); return p; }
float capHeight = Raw("H").GetBounds().Height, capTop = Raw("H").GetBounds().Y;
float Advance(string s, float cap) => Raw(s).GetBounds().Width * cap / capHeight;
// Text with capitals of height cap, centred, narrower where it would not fit. All text sits on one line height.
GraphicsPath Text(string s, float cx, float cy, float cap, float width) {
    var p = Raw(s); var b = p.GetBounds(); float k = cap / capHeight, kx = Math.Min(k, width / Math.Max(1, b.Width));
    if (kx < k * 0.8f) k = kx / 0.8f;
    var m = new Matrix(); m.Translate(cx, cy); m.Scale(kx, k); m.Translate(-(b.X + b.Width / 2), -(capTop + capHeight / 2)); p.Transform(m); return p;
}

// ---------------------------------------------------------------- keyboard
void Cap(Graphics g, float w) => Body(g, Round(5, 5, w, 54, shadow ? 7 : 12));
void KeyText(string name, string text) {
    float cap = text.Length > 2 ? 18 : text.Length == 2 ? 20 : 24, w = Math.Max(54, Advance(text, cap) + (text.Length > 1 ? 26 : 0));
    Add(name, w + 10, 64, g => { Cap(g, w); Symbol(g, Text(text, 5 + w / 2, 29.5f, cap, w - 14)); });
}
void KeyShape(string name, Func<float, float, float, GraphicsPath> shape) => Add(name, 64, 64, g => { Cap(g, 54); Symbol(g, shape(32, 29, 14)); });

var chars = new SortedSet<int>();
for (int c = 0x21; c < 0x7F; c++) if (c is < 'a' or > 'z') chars.Add(c);
for (int c = 0xA1; c <= 0xFF; c++) if (c is not (0xAD or >= 0xE0 and <= 0xFE and not 0xF7)) chars.Add(c);
foreach (var c in "ĂĄĆČĎĐĘĚĞĢĪĮİĶĹĻĽŁŃŅŇŐŒŔŘŚŞŠŢŤŪŮŰŲŹŻŽȘȚẞ€˚ˇ˘˙˛˝„”’«»№") chars.Add(c);
foreach (var (n, t) in new[] { ("Escape", "Esc"), ("Tab", "Tab"), ("CapsLock", "Caps"), ("Space", "Space"), ("Backspace", "Back"), ("Return", "Enter"), ("Insert", "Ins"), ("Delete", "Del"), ("Home", "Home"),
    ("End", "End"), ("PageUp", "PgUp"), ("PageDown", "PgDn"), ("PrintScreen", "Print"), ("ScrollLock", "Scroll"), ("Pause", "Pause"), ("Left Shift", "Shift"), ("Right Shift", "R Shift"), ("Left Ctrl", "Ctrl"),
    ("Right Ctrl", "R Ctrl"), ("Left Alt", "Alt"), ("Right Alt", "R Alt"), ("Left GUI", "Win"), ("Right GUI", "R Win"), ("Left Windows", "Win"), ("Right Windows", "R Win"), ("Left Command", "Cmd"),
    ("Right Command", "R Cmd"), ("Left Option", "Opt"), ("Right Option", "R Opt"), ("Application", "Menu"), ("Menu", "Menu"), ("NonUSBackslash", "<>"), ("Numlock", "Num"), ("Mute", "Mute"), ("VolumeUp", "Vol+"),
    ("VolumeDown", "Vol-"), ("MediaPlay", "Play"), ("MediaPlayPause", "Play"), ("MediaPause", "Pause"), ("MediaStop", "Stop"), ("MediaNextTrack", "Next"), ("MediaPreviousTrack", "Prev") })
    KeyText($"Key {n}", t);
for (int i = 1; i <= 24; i++) KeyText($"Key F{i}", $"F{i}");
for (int i = 0; i <= 9; i++) KeyText($"Key Keypad {i}", $"Num {i}");
foreach (var k in new[] { "/", "*", "-", "+", ".", "=", "," }) KeyText($"Key Keypad {k}", $"Num {k}");
KeyText("Key Keypad Enter", "Num Ent"); KeyText("Key", "Key");
foreach (int c in chars) KeyText($"Char {c:X4}", char.ConvertFromUtf32(c));
foreach (var d in new[] { "Up", "Down", "Left", "Right" }) KeyShape($"Key {d}", (x, y, s) => Arrow(d.ToLower(), x, y, s));

// ---------------------------------------------------------------- mouse: 54 wide, 74 high
void MouseBody(Graphics g, string part) {
    var body = Round(5, 5, 54, 74, 25); Body(g, body); float split = 34;
    Clipped(g, body, () => {
        if (part == "Left") Mark(g, Poly(5, 5, 32, 5, 32, split, 5, split));
        if (part == "Right") Mark(g, Poly(32, 5, 59, 5, 59, split, 32, split));
    });
    using var pen = new Pen(Edge(), LineWidth() * 0.65f); g.DrawLine(pen, 7, split, 57, split); g.DrawLine(pen, 32, 5, 32, split);
    var wheel = Round(27, 12, 10, 16, 5);
    if (part is "Middle" or "Wheel") Mark(g, wheel); else Fill(g, wheel, shadow ? Rgb(0x969696) : Rgb(0xC8CDCE));
    Line(g, wheel, Edge(), LineWidth() * 0.55f); Line(g, body, Edge(), LineWidth());
}
foreach (var b in new[] { "Left", "Middle", "Right" }) Add($"Mouse {b}", 64, 84, g => MouseBody(g, b));
foreach (var n in new[] { 1, 2 }) Add($"Mouse Side {n}", 64, 84, g => { MouseBody(g, ""); Symbol(g, Text($"M{n + 3}", 32, 55, 18, 40)); });
foreach (var d in new[] { "Up", "Down", "Left", "Right" }) Add($"Wheel {d}", 64, 84, g => { MouseBody(g, "Wheel"); Symbol(g, Tri(d.ToLower(), 32, 55, 10)); });

// ---------------------------------------------------------------- controllers: 64 x 64
void Disc(string name, string text, int colour = -1) => Add(name, 64, 64, g => { Body(g, Circle(32, 32, 27)); Symbol(g, Text(text, 32, 31, 27, 34), colour < 0 ? null : Rgb(colour)); });
void Shape(string name, string shape, int colour) {
    const float r = 13; var p = shape switch {
        "cross" => Segments([32 - r * 0.85f, 31 - r * 0.85f, 32 + r * 0.85f, 31 + r * 0.85f], [32 + r * 0.85f, 31 - r * 0.85f, 32 - r * 0.85f, 31 + r * 0.85f]),
        "circle" => Circle(32, 31, r), "square" => Round(32 - r * 0.88f, 31 - r * 0.88f, r * 1.76f, r * 1.76f, 1.5f), _ => Poly(32, 30 - r * 1.05f, 32 + r * 1.08f, 30 + r * 0.72f, 32 - r * 1.08f, 30 + r * 0.72f) };
    Add(name, 64, 64, g => { Body(g, Circle(32, 32, 27)); Symbol(g, Stroke(p, 5.2f), Rgb(colour)); });
}
void Plate(string name, Func<GraphicsPath> shape, float cx, float cy, string text, float cap, float width, float w = 64) => Add(name, w, 64, g => { Body(g, shape()); Symbol(g, Text(text, cx, cy, cap, width)); });
GraphicsPath Bumper(bool left) => left ? Curve(7, 47, 10, 26, 25, 16, 60, 16, 69, 23, 69, 40, 61, 48, 25, 48) : Curve(67, 47, 64, 26, 49, 16, 14, 16, 5, 23, 5, 40, 13, 48, 49, 48);
GraphicsPath Trigger(bool left) => left ? Curve(11, 55, 9, 30, 21, 9, 42, 6, 53, 13, 55, 36, 51, 55, 32, 59) : Curve(53, 55, 55, 30, 43, 9, 22, 6, 11, 13, 9, 36, 13, 55, 32, 59);
void Shoulders(string fam, string lb, string rb, string lt, string rt) {
    Plate($"{fam} leftshoulder", () => Bumper(true), 40, 32, lb, 21, 42, 74); Plate($"{fam} rightshoulder", () => Bumper(false), 34, 32, rb, 21, 42, 74);
    Plate($"{fam} lefttrigger", () => Trigger(true), 32, 32, lt, 21, 32); Plate($"{fam} righttrigger", () => Trigger(false), 32, 32, rt, 21, 32);
}
void Pill(string name, string text) { float w = Math.Max(56, Advance(text, 17) + 28); Plate(name, () => Round(5, 14, w, 36, 18), 5 + w / 2, 31, text, 17, w - 16, w + 10); }
void Small(string name, GraphicsPath symbol) => Add(name, 64, 64, g => { Body(g, Circle(32, 32, 24)); Symbol(g, symbol); });
var Bars = Stroke(Segments([22f, 23, 42, 23], [22f, 31, 42, 31], [22f, 39, 42, 39]), 4);
var Views = Stroke(Segments([20f, 21, 35, 21, 35, 33, 20, 33, 20, 21], [40f, 28, 44, 28, 44, 41, 28, 41, 28, 38]), 3.2f);
var Share = Stroke(Segments([22f, 33, 22, 42, 42, 42, 42, 33], [32f, 36, 32, 20], [26f, 26, 32, 20, 38, 26]), 3.6f);

// Sticks: the whole stick, one direction, the stick pressed in.
void Sticks(string fam, string side, string letter, bool pad = false) {
    void Stick(Graphics g, string? dir, bool press) {
        Body(g, Circle(32, 32, 27));
        float dx = dir == "left" ? -1 : dir == "right" ? 1 : 0, dy = dir == "up" ? -1 : dir == "down" ? 1 : 0;
        if (pad) Line(g, Circle(32, 32, 20), Edge(), LineWidth() * 0.4f);
        else { var top = Circle(32 + dx * 6, 32 + dy * 6, 15); Fill(g, top, shadow ? Rgb(0xB4B4B4) : Rgb(0xD3D8D9)); Line(g, top, Edge(), LineWidth() * 0.6f); }
        if (letter != "") Symbol(g, Text(letter, 32 + dx * 6 * (pad ? -0.8f : 1), 31 + dy * 6 * (pad ? -0.8f : 1), 15, 18));
        if (dir != null) MarkShape(g, Tri(dir, 32 + dx * 24, 32 + dy * 24, 9));
        if (press) MarkShape(g, Arrow("down", 32, 9, 10));
        if (dir == null && !press) foreach (var d in new[] { "up", "down", "left", "right" }) MarkShape(g, Tri(d, 32 + (d == "left" ? -25 : d == "right" ? 25 : 0), 32 + (d == "up" ? -25 : d == "down" ? 25 : 0), 6));
    }
    Add($"{fam} {side}stick*", 64, 64, g => Stick(g, null, false)); Add($"{fam} {side}stick", 64, 64, g => Stick(g, null, true));
    foreach (var (axis, dir) in new[] { ("x-", "left"), ("x+", "right"), ("y-", "up"), ("y+", "down") }) Add($"{fam} {side}{axis}", 64, 64, g => Stick(g, dir, false));
}
Sticks("pad", "left", "L"); Sticks("pad", "right", "R"); Sticks("gc", "left", ""); Sticks("gc", "right", "C"); Sticks("switchmini", "left", ""); Sticks("steam1", "right", "R", true);
void Dpad(string name, string dir, bool round) => Add(name, 64, 64, g => {
    float dx = dir == "left" ? -1 : dir == "right" ? 1 : 0, dy = dir == "up" ? -1 : dir == "down" ? 1 : 0;
    if (round) { Body(g, Circle(32, 32, 27)); Line(g, Circle(32, 32, 20), Edge(), LineWidth() * 0.4f); MarkShape(g, Tri(dir, 32 + dx * 13, 32 + dy * 13, 9)); return; }
    var plus = PlusShape(27, 10); Body(g, plus);
    Clipped(g, plus, () => Mark(g, Moved(Round(-10, -10, 20, 20, 0.1f), 32 + dx * 20, 32 + dy * 20))); Line(g, plus, Edge(), LineWidth());
    Symbol(g, Tri(dir, 32 + dx * 18, 32 + dy * 18, 6), Rgb(0x3D2600));
});
foreach (var d in new[] { "up", "down", "left", "right" }) { Dpad($"pad dp{d}", d, false); Dpad($"steam1 dp{d}", d, true); }

const int Green = 0x2F8A1C, Red = 0xC01C18, Blue = 0x1D5CC0, Amber = 0xB87400, Pink = 0xC23A86, Teal = 0x0A8F6A;
Disc("xbox a", "A", Green); Disc("xbox b", "B", Red); Disc("xbox x", "X", Blue); Disc("xbox y", "Y", Amber);
Shoulders("xbox", "LB", "RB", "LT", "RT"); Small("xbox back", Views); Small("xbox start", Bars); Small("xbox misc1", Share);
Pill("xbox360 back", "BACK"); Pill("xbox360 start", "START"); Pill("xbox guide", "GUIDE");
Shape("ps a", "cross", Blue); Shape("ps b", "circle", Red); Shape("ps x", "square", Pink); Shape("ps y", "triangle", Teal);
Shoulders("ps", "L1", "R1", "L2", "R2");
Pill("ps3 back", "SELECT"); Pill("ps3 start", "START"); Pill("ps4 back", "SHARE"); Pill("ps4 start", "OPTIONS"); Pill("ps5 back", "CREATE"); Pill("ps5 start", "OPTIONS"); Pill("ps guide", "HOME"); Pill("ps misc1", "MUTE");
// SDL names a button by its place: east ("b") is X on a GameCube controller and west ("x") is B.
Disc("gc a", "A", Green); Disc("gc x", "B", Red);
GraphicsPath Kidney(bool upright) { var p = Curve(17, 48, 11, 32, 16, 16, 30, 7, 46, 8, 53, 19, 46, 30, 41, 38, 38, 50, 28, 57); if (!upright) { var m = new Matrix(); m.RotateAt(68, new PointF(32, 32)); p.Transform(m); } return p; }
Plate("gc b", () => Kidney(true), 29, 27, "X", 20, 24); Plate("gc y", () => Kidney(false), 34, 28, "Y", 20, 24);
foreach (var n in new[] { "rightshoulder", "back" }) Plate($"gc {n}", () => Round(4, 15, 56, 34, 9), 32, 31, "Z", 21, 40);
Plate("gc lefttrigger", () => Trigger(true), 32, 32, "L", 23, 32); Plate("gc righttrigger", () => Trigger(false), 32, 32, "R", 23, 32); Pill("gc start", "START"); Pill("gc guide", "HOME");
foreach (var (n, t) in new[] { ("a", "B"), ("b", "A"), ("x", "Y"), ("y", "X") }) Disc($"switch {n}", t);
Shoulders("switch", "L", "R", "ZL", "ZR"); Disc("switch back", "\u2212"); Disc("switch start", "+"); Small("switch guide", Poly(32, 17, 47, 31, 42, 31, 42, 45, 35, 45, 35, 36, 29, 36, 29, 45, 22, 45, 22, 31, 17, 31));
void Square(string name, GraphicsPath symbol) => Add(name, 64, 64, g => { Body(g, Round(8, 8, 48, 48, 11)); Symbol(g, symbol); });
foreach (var n in new[] { "switch misc1", "switchleft guide" }) Square(n, Stroke(Circle(32, 31, 10), 5));
Square("switch misc2", Text("C", 32, 31, 25, 28));
void Paddle(string name, string text) => Plate(name, () => Round(12, 5, 40, 54, 14), 32, 31, text, 19, 32);
void Rail(string name, string text) => Pill(name, text);
Paddle("switch2 paddle1", "GR"); Paddle("switch2 paddle2", "GL");
Rail("switchpair paddle1", "R SR"); Rail("switchpair paddle2", "L SL"); Rail("switchpair paddle3", "R SL"); Rail("switchpair paddle4", "L SR"); Rail("switchmini leftshoulder", "SL"); Rail("switchmini rightshoulder", "SR");
// One Joy-Con held sideways: the pictures are upright for the player.
foreach (var (n, d) in new[] { ("a", "down"), ("b", "right"), ("x", "left"), ("y", "up") }) Add($"switchleft {n}", 64, 64, g => { Body(g, Circle(32, 32, 27)); Symbol(g, Tri(d, 32, 32, 13)); });
Disc("switchleft start", "\u2212"); Plate("switchleft paddle2", () => Bumper(true), 40, 32, "L", 21, 42, 74); Plate("switchleft paddle4", () => Trigger(true), 32, 32, "ZL", 21, 32);
foreach (var (n, t) in new[] { ("a", "A"), ("b", "X"), ("x", "B"), ("y", "Y") }) Disc($"switchright {n}", t);
Plate("switchright paddle1", () => Bumper(false), 34, 32, "R", 21, 42, 74); Plate("switchright paddle3", () => Trigger(false), 32, 32, "ZR", 21, 32);
// steam1: the Steam Controller of 2015, coloured letters; steam2: the second one and the Steam Deck.
foreach (var (n, t, c) in new[] { ("a", "A", Green), ("b", "B", Red), ("x", "X", Blue), ("y", "Y", Amber) }) { Disc($"steam1 {n}", t, c); Disc($"steam2 {n}", t); }
Shoulders("steam1", "LB", "RB", "LT", "RT"); Shoulders("steam2", "L1", "R1", "L2", "R2"); Pill("steam1 guide", "STEAM"); Pill("steam2 guide", "STEAM");
Small("steam1 back", Tri("left", 31, 32, 10)); Small("steam1 start", Tri("right", 33, 32, 10)); Small("steam2 back", Views); Small("steam2 start", Bars);
Plate("steam2 misc1", () => Round(5, 14, 56, 36, 18), 33, 20, "...", 24, 44, 66);
Paddle("steam1 paddle1", "RG"); Paddle("steam1 paddle2", "LG"); Paddle("steam2 paddle1", "R4"); Paddle("steam2 paddle2", "L4"); Paddle("steam2 paddle3", "R5"); Paddle("steam2 paddle4", "L5");
foreach (var (n, t) in new[] { ("touchpad", "L"), ("misc2", "R") }) Add($"steam2 {n}", 64, 64, g => { Body(g, Round(5, 5, 54, 54, 8)); Symbol(g, Text(t, 32, 40, 19, 30)); MarkShape(g, Arrow("down", 32, 18, 9)); });
// SDL's paddle1 to paddle4 are right upper, left upper, right lower, left lower; the labels are the Xbox Elite's.
foreach (var (n, t) in new[] { ("paddle1", "P1"), ("paddle2", "P3"), ("paddle3", "P2"), ("paddle4", "P4") }) Paddle($"pad {n}", t);
Paddle("ps5 paddle1", "RB"); Paddle("ps5 paddle2", "LB"); Pill("ps5 paddle3", "R FN"); Pill("ps5 paddle4", "L FN");
for (int i = 1; i <= 6; i++) Pill($"pad misc{i}", $"MISC {i}");
foreach (var f in new[] { "ps", "pad" }) Plate($"{f} touchpad", () => Round(5, 10, 76, 44, 8), 43, 31, "TOUCH", 17, 62, 86);
Add("blank", 64, 64, g => Body(g, Circle(32, 32, 27)));   // laid over a button of the game before a picture that would not hide it
Add("none", 64, 64, g => { Body(g, Round(5, 5, 54, 54, 12)); Symbol(g, Text("?", 32, 32, 28, 36)); });   // an action without an input
// The plus between two buttons that go together, and the marks of the guides.
Add("plus", 40, 64, g => { var p = Segments([20f, 20, 20, 44], [8f, 32, 32, 32]); Line(g, Stroke(p, 6), Color.Black, 5); Fill(g, Stroke(p, 6), shadow ? Ink() : Color.White); });
foreach (var d in new[] { "up", "down", "left", "right" }) Add($"arrow {d}", 48, 64, g => MarkShape(g, Arrow(d, 24, 32, 17)));
Add("burst", 40, 64, g => { foreach (var (a, l) in new[] { (-0.9, 12.0), (-0.2, 14.0), (0.5, 12.0) }) { var p = Segments([(float)(8 + Math.Cos(a) * 7), (float)(32 + Math.Sin(a) * 7), (float)(8 + Math.Cos(a) * (7 + l)), (float)(32 + Math.Sin(a) * (7 + l))]); MarkShape(g, Stroke(p, 5)); } });

// ---------------------------------------------------------------- sheet
var names = new HashSet<string>(); foreach (var i in icons) if (!names.Add(i.Name)) throw new Exception($"{i.Name} is drawn twice");
var all = icons.Select(i => (i.Name, i.W, i.H, i.Draw, Teal: false)).ToList();
if (!shadow) all.AddRange(icons.Select(i => ("teal " + i.Name, i.W, i.H, i.Draw, true)));
const int SheetWidth = 2048; int px = 0, py = 0, row = 0; var places = new List<Rectangle>();
foreach (var i in all) {
    int w = (int)Math.Ceiling((i.W + 2 * Margin) * Scale), h = (int)Math.Ceiling((i.H + 2 * Margin) * Scale);
    if (px + w > SheetWidth) { px = 0; py += row; row = 0; }
    places.Add(new Rectangle(px, py, w, h)); px += w; row = Math.Max(row, h);
}
using var sheet = new Bitmap(SheetWidth, py + row, PixelFormat.Format32bppArgb);
for (int n = 0; n < all.Count; n++) {
    teal = all[n].Teal; var r = places[n]; const int Over = 4;
    using var big = new Bitmap(r.Width * Over, r.Height * Over, PixelFormat.Format32bppPArgb);
    using (var g = Graphics.FromImage(big)) { g.SmoothingMode = SmoothingMode.AntiAlias; g.PixelOffsetMode = PixelOffsetMode.HighQuality; g.ScaleTransform(Over * Scale, Over * Scale); g.TranslateTransform(Margin, Margin); all[n].Draw(g); }
    using var s = Graphics.FromImage(sheet); s.InterpolationMode = InterpolationMode.HighQualityBicubic; s.PixelOffsetMode = PixelOffsetMode.HighQuality; s.CompositingMode = CompositingMode.SourceCopy; s.DrawImage(big, r);
}
using var png = new MemoryStream(); sheet.Save(png, ImageFormat.Png); var bytes = png.ToArray();
var o = new StringBuilder("// Generated by tools/button-icons/gen.cs; do not edit. The button icons: a PNG sheet, and where each icon is in it.\n");
o.Append(FormattableString.Invariant($"constexpr float kIconScale = {Scale}f;  // pixels per unit; a key cap is 54 units high\nconstexpr int kIconMargin = {Margin};   // units around each icon\n"));
o.Append("struct IconPlace { const char* name; uint16_t x, y, w, h; };\nconstexpr IconPlace kIconPlaces[] = {\n");
for (int n = 0; n < all.Count; n++) o.Append($"    {{\"{all[n].Name}\", {places[n].X}, {places[n].Y}, {places[n].Width}, {places[n].Height}}},\n");
o.Append($"}};\nconstexpr uint8_t kIconSheet[{bytes.Length}] = {{\n");
for (int i = 0; i < bytes.Length; i += 32) o.Append(string.Join(",", bytes.Skip(i).Take(32))).Append(",\n");
o.Append("};\n"); File.WriteAllText(args[1], o.ToString());
if (args.Length > 2) { sheet.Save(Path.Combine(args[2], $"icons_{args[0]}.png")); }
Console.WriteLine($"{all.Count} icons, sheet {sheet.Width}x{sheet.Height}, png {bytes.Length} bytes");
