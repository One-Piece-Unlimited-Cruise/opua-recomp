// Button pictures with the input that is bound now (not in the game). Every picture of One Piece Unlimited Adventure (RIPEAF,
// RIPJAF) that shows a Wii Remote / Nunchuk button (vault entities/button-art lists them) is rebuilt when the game loads it, and
// drawn again whenever a binding or the device in use changes (OpuaPcArt_Update). tools/pcart_gen ran the recipes on the
// disc pictures and recorded, per picture, the drawing operations that use the game picture (copies, stretches, mirrors,
// clears: geometry only), the places of the buttons and a layer with the marks (pc_art.inc). Here the operations are
// replayed on the user's own disc picture and the bound inputs (op_controls.cpp Prompt, button_icons.cpp) are drawn into the
// places, so no game pixels are stored. The Controls page's "Wii (original pictures)" keeps the game's art from the next
// load on. A picture whose size differs from the one recorded keeps the game's art. Ported from the Unlimited Cruise 2
// recompilation's pc_pictures.cpp; OPUA keeps almost all of these pictures as frames of shared ALTX atlases, so the
// swap works on whole atlases.
//
// OPUA texture objects (Ghidra opua, vault references/altx "Runtime objects"; both kinds keep a u16 refcount at +0 and
// the vtable at +4):
//  - ALTextureLoader::LoadAltx(self, stream) 80269d5c builds one root texture (factory *(0x8044AE38) vt+0x10) that owns
//    the sheet image (root+0x20; SetImage = SetupTexObj 80287dc8 at vt+0x2C) and, when the atlas has more than one
//    entry, one ALTextureInstance child per entry (0x40 bytes, ctor 802696c0): child+8 = entry id (in the texture share
//    list 803E7494), child+0x1C = its bounds (+0 frame count, +8 heap copy of s16 x, y, w, h texel rects), child+0x38 =
//    the root, root+0x24 = first child, child+0x3C = next. Sprites (ALSpriteGCDraw::Draw 80284e90) take the quad size
//    from the frame rect and the UVs from rect / the root's width and height (+0x2C / +0x2E) at draw time. So the
//    wrapper on LoadAltx gives the root a new, possibly taller sheet (frames that grew go into free transparent space
//    or new rows at the bottom) and rewrites those frames' rects, before anything draws them.
//  - A standalone ALIG (role 0x42) becomes a texture in ALTexture::LoadById(id) 80268918: factory texture, SetImage,
//    image release, key at +8, share-list add; its default bounds follow the texture size. The wrapper on LoadById
//    gives such a texture the PC image through SetImage again.
//  - New images: ALImage::CreateByFourCc(fourCcLE, w, h) 801f48d0 ('G5A3' for atlas sheets: 16 bits a texel, so a
//    rebuilt sheet costs twice the GACC original; 'GC32' for the small standalone pictures). ALImageGC: u16 w +8,
//    h +0xA, pixels +0xC; vt+0x10 release, vt+0x24 FourCC. SetupTexObj sets the texture's layer count (+0x3A) for the
//    two-layer formats only, so it is written 1 before a single-layer image goes in.
#include "hle_stubs.h"
#include "abi_bridge.h"
#include "guest_call.h"
#include "guest_function_imports.h"
#include "gx_texel.h"
#include "memory.h"
#include "button_icons.h"
#include "op_controls.h"
#include "runtime_config.h"
#include "runtime_log.h"
#include "hle/opua/opua_hle_switch.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <tuple>
#include <vector>

extern "C" void GxNotifyGuestRamDmaWrite(uint32_t addr, uint32_t size);

namespace {

#include "pc_art.inc"

using OpuaGuest::Call;

const uint32_t kLoadAltx = MKW_GADDR(80269D5C);
const uint32_t kLoadById = MKW_GADDR(80268918);
const uint32_t kImageCreateByFourCc = MKW_GADDR(801F48D0);
constexpr uint32_t kFourCcGacc = 0x43434147, kFourCcGa4c = 0x43344147, kFourCcG5a3 = 0x33413547, kFourCcGc32 = 0x32334347,
                   kFourCcGccp = 0x50434347, kFourCcG565 = 0x35363547, kFourCcGia4 = 0x34414947, kFourCcGia8 = 0x38414947,
                   kFourCcGci4 = 0x34494347, kFourCcGci8 = 0x38494347;

bool GuestPtr(uint32_t p) { return (p >= 0x80000000u && p < 0x81800000u) || (p >= 0x90000000u && p < 0x94000000u); }
uint32_t VFunc(uint32_t obj, uint32_t off) { return Memory::Read32(Memory::Read32(obj + 4) + off); }

struct Image {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;
    static Image Make(int w, int h) { Image i; i.w = w; i.h = h; i.rgba.assign(static_cast<size_t>(w) * h * 4, 0); return i; }
    bool Empty() const { return w <= 0 || h <= 0; }
    uint8_t* At(int x, int y) { return &rgba[(static_cast<size_t>(y) * w + x) * 4]; }
    const uint8_t* At(int x, int y) const { return &rgba[(static_cast<size_t>(y) * w + x) * 4]; }
};

// Source-over with straight alpha.
void BlendPixel(uint8_t* d, const uint8_t* s) {
    const float sa = s[3] / 255.f, da = d[3] / 255.f, oa = sa + da * (1 - sa);
    if (oa <= 0) { d[0] = d[1] = d[2] = d[3] = 0; return; }
    for (int c = 0; c < 3; ++c) d[c] = static_cast<uint8_t>(std::clamp(std::lround((s[c] * sa + d[c] * da * (1 - sa)) / oa), 0L, 255L));
    d[3] = static_cast<uint8_t>(std::clamp(std::lround(oa * 255), 0L, 255L));
}

Image Crop(const Image& s, int x, int y, int w, int h) {
    Image o = Image::Make(w, h);
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i)
            if (x + i >= 0 && y + j >= 0 && x + i < s.w && y + j < s.h) std::memcpy(o.At(i, j), s.At(x + i, y + j), 4);
    return o;
}

const PcArtPic* FindArt(uint32_t id, bool atlasFrame) {
    static const uint8_t disc = std::strcmp(::GuestRegion::CurrentFacts().gameId, "RIPJAF") == 0 ? 2 : 1;
    for (const PcArtPic& p : kPcArtPics)
        if ((p.disc == 0 || p.disc == disc) && (p.atlas != 0) == atlasFrame && (atlasFrame ? p.id == id : (p.id & 0xFFFFFFu) == (id & 0xFFFFFFu))) return &p;
    return nullptr;
}

// The recorded canvas operations on the game picture: drawImage(src, sx, sy, sw, sh, dx, dy, dw, dh) and
// clearRect(dx, dy, dw, dh) under the 2D transform m (a, b, c, d, e, f), with the canvas's sampling (bilinear while
// imageSmoothingEnabled, else nearest; sampling stays inside the source rectangle) and source-over compositing; then the
// marks over it (DrawButtons adds the inputs). Kind 2 draws the caption ink of a source (CaptionInk). srcs[0] is the picture itself, srcs[k] the
// picture p.srcIds[k - 1].
//
// CaptionInk: the caption letters of a PlayGuide picture without its panel, as tools/pcart_gen/pcart_opua.js inkLayer
// cuts them (keep the two in step): only rows y0 .. y0 + h; in the 3 rows above the cap a pixel stays only when a white
// fill pixel (every channel > 215, alpha > 200) lies 1-3 rows below it, one column aside, inside the cap rows; neutral
// pixels (|r - g| < 40 and |g - b| < 40) stay as they are; a navy pixel darkened toward black is the outline's edge over
// the panel (navy 0, 18, 128): black with coverage 1 - b / 128 (when above 0.12), alpha 255 * cover * min(1, a / 160 + 0.3).
Image CaptionInk(const Image& src, int y0, int h) {
    Image out = Image::Make(src.w, src.h);
    auto white = [&](int x, int y) {
        if (x < 0 || x >= src.w || y < 0 || y >= src.h) return false;
        const uint8_t* p = src.At(x, y);
        return p[0] > 215 && p[1] > 215 && p[2] > 215 && p[3] > 200;
    };
    auto ownOutline = [&](int x, int y) {
        for (int yy = y + 1; yy <= y + 3; ++yy)
            for (int xx = x - 1; xx <= x + 1; ++xx)
                if (yy - y0 >= 3 && yy < y0 + h && white(xx, yy)) return true;
        return false;
    };
    for (int y = std::max(0, y0); y < std::min(src.h, y0 + h); ++y)
        for (int x = 0; x < src.w; ++x) {
            if (y - y0 < 3 && !ownOutline(x, y)) continue;
            const uint8_t* p = src.At(x, y);
            uint8_t* d = out.At(x, y);
            const int r = p[0], g = p[1], b = p[2], a = p[3];
            if (std::abs(r - g) < 40 && std::abs(g - b) < 40) { std::memcpy(d, p, 4); continue; }
            const double cover = std::clamp(1.0 - b / 128.0, 0.0, 1.0);
            if (cover > 0.12) { d[0] = d[1] = d[2] = 0; d[3] = static_cast<uint8_t>(std::lround(255 * cover * std::min(1.0, a / 160.0 + 0.3))); }
        }
    return out;
}

Image ReplayArt(const PcArtPic& p, const std::vector<const Image*>& srcs) {
    Image out = Image::Make(p.w, p.h);
    std::map<std::tuple<int, int, int>, Image> inks;
    for (uint32_t k = 0; k < p.opCount; ++k) {
        const PcArtOp& o = p.ops[k];
        if (o.kind == 0 && o.dw == 0 && o.dh == 0) continue;  // the placeholder of a picture without operations
        if (o.kind != 1 && (o.src >= srcs.size() || !srcs[o.src])) continue;
        const Image* sp = o.kind != 1 ? srcs[o.src] : srcs[0];
        if (o.kind == 2) {
            const auto key = std::make_tuple(static_cast<int>(o.src), static_cast<int>(o.f0), static_cast<int>(o.f1));
            auto it = inks.find(key);
            if (it == inks.end()) it = inks.emplace(key, CaptionInk(*sp, static_cast<int>(o.f0), static_cast<int>(o.f1))).first;
            sp = &it->second;
        }
        const Image& src = *sp;
        const float a = o.m[0], b = o.m[1], c = o.m[2], d = o.m[3], e = o.m[4], f = o.m[5];
        const float det = a * d - b * c;
        if (det == 0) continue;
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        for (int i = 0; i < 4; ++i) {
            const float ux = o.dx + ((i & 1) ? o.dw : 0), uy = o.dy + ((i & 2) ? o.dh : 0);
            const float X = a * ux + c * uy + e, Y = b * ux + d * uy + f;
            x0 = std::min(x0, X); x1 = std::max(x1, X); y0 = std::min(y0, Y); y1 = std::max(y1, Y);
        }
        const float rx0 = std::min(o.dx, o.dx + o.dw), rx1 = std::max(o.dx, o.dx + o.dw);
        const float ry0 = std::min(o.dy, o.dy + o.dh), ry1 = std::max(o.dy, o.dy + o.dh);
        for (int py = std::max(0, static_cast<int>(std::floor(y0))); py < std::min(out.h, static_cast<int>(std::ceil(y1))); ++py) {
            for (int px = std::max(0, static_cast<int>(std::floor(x0))); px < std::min(out.w, static_cast<int>(std::ceil(x1))); ++px) {
                const float X = px + 0.5f - e, Y = py + 0.5f - f;
                const float ux = (d * X - c * Y) / det, uy = (-b * X + a * Y) / det;
                if (ux < rx0 || ux >= rx1 || uy < ry0 || uy >= ry1) continue;
                uint8_t* dst = out.At(px, py);
                if (o.kind == 1) { dst[0] = dst[1] = dst[2] = dst[3] = 0; continue; }
                const float sxf = o.sx + (ux - o.dx) * o.sw / o.dw, syf = o.sy + (uy - o.dy) * o.sh / o.dh;
                const int sxl = static_cast<int>(std::floor(std::min(o.sx, o.sx + o.sw))), sxh = static_cast<int>(std::ceil(std::max(o.sx, o.sx + o.sw))) - 1;
                const int syl = static_cast<int>(std::floor(std::min(o.sy, o.sy + o.sh))), syh = static_cast<int>(std::ceil(std::max(o.sy, o.sy + o.sh))) - 1;
                auto texel = [&](int x, int y) {
                    x = std::clamp(x, std::max(0, sxl), std::min(src.w - 1, sxh));
                    y = std::clamp(y, std::max(0, syl), std::min(src.h - 1, syh));
                    return src.At(x, y);
                };
                uint8_t s4[4];
                if (o.smooth) {
                    // Bilinear on premultiplied colour; a squeezed source (the help strips' captions at 75-99 %) is
                    // averaged over its footprint across x, as the browser's downscale does, instead of one sample.
                    const float scaleX = std::fabs(o.sw / o.dw);
                    const int subs = scaleX > 1.01f ? 4 : 1;
                    float acc[4] = {0, 0, 0, 0};
                    for (int sub = 0; sub < subs; ++sub) {
                        const float off = subs > 1 ? ((sub + 0.5f) / subs - 0.5f) * scaleX : 0.f;
                        const float fx = sxf + off - 0.5f, fy = syf - 0.5f;
                        const int ix = static_cast<int>(std::floor(fx)), iy = static_cast<int>(std::floor(fy));
                        const float tx = fx - ix, ty = fy - iy;
                        for (int j = 0; j < 4; ++j) {
                            const uint8_t* t = texel(ix + (j & 1), iy + (j >> 1));
                            const float wgt = ((j & 1) ? tx : 1 - tx) * ((j >> 1) ? ty : 1 - ty) / subs, al = t[3] / 255.f;
                            acc[0] += t[0] * al * wgt; acc[1] += t[1] * al * wgt; acc[2] += t[2] * al * wgt; acc[3] += al * wgt;
                        }
                    }
                    for (int ch = 0; ch < 3; ++ch) s4[ch] = static_cast<uint8_t>(std::clamp(std::lround(acc[3] > 0 ? acc[ch] / acc[3] : 0), 0L, 255L));
                    s4[3] = static_cast<uint8_t>(std::clamp(std::lround(acc[3] * 255), 0L, 255L));
                } else {
                    std::memcpy(s4, texel(static_cast<int>(std::floor(sxf)), static_cast<int>(std::floor(syf))), 4);
                }
                BlendPixel(dst, s4);
            }
        }
    }
    for (int y = 0; y < p.gh; ++y)
        for (int x = 0; x < p.gw; ++x) {
            const int tx = p.gx + x, ty = p.gy + y;
            if (tx >= 0 && ty >= 0 && tx < out.w && ty < out.h) BlendPixel(out.At(tx, ty), &p.glyph[(static_cast<size_t>(y) * p.gw + x) * 4]);
        }
    return out;
}

// A game image object (ALImageGC) as straight RGBA. Two-layer formats: colour layer, then the alpha layer (grey).
bool DecodeImage(const CpuContext& c, uint32_t img, Image& out, uint32_t& fourCc) {
    if (!GuestPtr(img)) return false;
    fourCc = Call(c, VFunc(img, 0x24), {img});
    const int w = Memory::Read16(img + 8), h = Memory::Read16(img + 0xA);
    const uint32_t px = Memory::Read32(img + 0xC);
    if (!GuestPtr(px) || w <= 0 || h <= 0 || w > 1024 || h > 1024) return false;
    int colour = -1, alpha = -1;
    switch (fourCc) {
    case kFourCcGacc: colour = 14; alpha = 14; break;
    case kFourCcGa4c: colour = 14; alpha = 0; break;
    case kFourCcG5a3: colour = 5; break;
    case kFourCcGc32: colour = 6; break;
    case kFourCcGccp: colour = 14; break;
    case kFourCcG565: colour = 4; break;
    case kFourCcGia4: colour = 2; break;
    case kFourCcGia8: colour = 3; break;
    case kFourCcGci4: colour = 0; break;
    case kFourCcGci8: colour = 1; break;
    default: return false;
    }
    const size_t l0 = OpuaGx::ByteSize(colour, w, h), l1 = alpha >= 0 ? OpuaGx::ByteSize(alpha, w, h) : 0;
    std::vector<uint8_t> bytes(l0 + l1);
    for (size_t i = 0; i < bytes.size(); ++i) bytes[i] = Memory::Read8(px + static_cast<uint32_t>(i));
    std::vector<uint8_t> col = OpuaGx::Decode(colour, w, h, bytes.data());
    if (alpha >= 0) {
        const std::vector<uint8_t> al = OpuaGx::Decode(alpha, w, h, bytes.data() + l0);
        for (size_t i = 0; i < static_cast<size_t>(w) * h; ++i) col[i * 4 + 3] = al[i * 4 + 1];
    }
    out.w = w; out.h = h; out.rgba = std::move(col);
    return true;
}

// Straight RGBA as GX RGB5A3 (4 x 4 tiles, big-endian; opaque texels RGB555, others ARGB3444).
std::vector<uint8_t> EncodeRgb5a3(int w, int h, const uint8_t* rgba) {
    std::vector<uint8_t> out(OpuaGx::ByteSize(5, w, h), 0);
    uint8_t* d = out.data();
    for (int ty = 0; ty < h; ty += 4) for (int tx = 0; tx < w; tx += 4)
        for (int i = 0; i < 16; ++i, d += 2) {
            const int x = tx + (i & 3), y = ty + (i >> 2);
            uint8_t p[4] = {0, 0, 0, 0};
            if (x < w && y < h) std::memcpy(p, &rgba[(static_cast<size_t>(y) * w + x) * 4], 4);
            uint16_t v;
            if (p[3] >= 0xF8) v = static_cast<uint16_t>(0x8000 | ((p[0] >> 3) << 10) | ((p[1] >> 3) << 5) | (p[2] >> 3));
            else v = static_cast<uint16_t>(((p[3] >> 5) << 12) | ((p[0] >> 4) << 8) | ((p[1] >> 4) << 4) | (p[2] >> 4));
            d[0] = static_cast<uint8_t>(v >> 8); d[1] = static_cast<uint8_t>(v);
        }
    return out;
}

std::vector<uint8_t> Encode(uint32_t fourCc, const Image& pic) {
    return fourCc == kFourCcGc32 ? OpuaGx::EncodeRgba8(pic.w, pic.h, pic.rgba.data()) : EncodeRgb5a3(pic.w, pic.h, pic.rgba.data());
}

// The inputs that are bound now, drawn into the places of a picture.
void DrawButtons(Image& im, const PcArtPic& p) {
    const std::string device = ButtonIcons::PromptDevice();
    for (uint32_t i = 0; i < p.slotCount; ++i) {
        const PcArtSlot& s = p.slots[i];
        std::vector<std::string> icons;
        for (const OpControls::PromptInput& input : OpControls::Prompt(s.name, device)) {
            icons.push_back(ButtonIcons::Name(device, input.input, input.wholeStick));
            if (s.teal && ButtonIcons::Find("teal " + icons.back())) icons.back() = "teal " + icons.back();
        }
        if (s.cover) ButtonIcons::Draw(im.rgba.data(), im.w, im.h, "blank", s.x + s.w / 2, s.y + s.h / 2, s.h);  // over the game's own button
        ButtonIcons::DrawRow(im.rgba.data(), im.w, im.h, icons, s.x, s.y - 1.5f, s.w, s.h + 3.0f, s.h, 1.0f, 0);
    }
}

// Pictures handed to the game, kept to draw them again in place when a binding or the device changes. The game frees a
// texture without a word, so one is only touched while its memory still holds exactly what was written there.
struct Button { const PcArtPic* art; int x, y; Image pic; };  // a picture without its inputs, and where it is on the sheet
struct Live { uint32_t px = 0, fourCc = 0; Image sheet; std::vector<Button> buttons; std::vector<uint8_t> texels; };
std::vector<Live> g_live;

Image Compose(const Live& live) {
    Image out = live.sheet;
    for (const Button& b : live.buttons) {
        Image pic = b.pic;
        DrawButtons(pic, *b.art);
        for (int y = 0; y < pic.h; ++y) for (int x = 0; x < pic.w; ++x)
            if (b.x + x < out.w && b.y + y < out.h) std::memcpy(out.At(b.x + x, b.y + y), pic.At(x, y), 4);
    }
    return out;
}

// A new image of pic's size in `fourCc` ('G5A3' or 'GC32'), allocated in whole 4 x 4 tiles and then given the
// picture's true size, so SetImage builds a texture of exactly that size.
uint32_t MakeImage(const CpuContext& c, uint32_t fourCc, const Image& pic) {
    const int pw = (pic.w + 3) & ~3, ph = (pic.h + 3) & ~3;
    const uint32_t img = Call(c, kImageCreateByFourCc, {fourCc, static_cast<uint32_t>(pw), static_cast<uint32_t>(ph)});
    const uint32_t px = GuestPtr(img) ? Memory::Read32(img + 0xC) : 0;
    if (!GuestPtr(px)) {
        if (GuestPtr(img)) Call(c, VFunc(img, 0x10), {img});
        return 0;
    }
    const std::vector<uint8_t> tex = Encode(fourCc, pic);
    if (tex.size() != OpuaGx::ByteSize(fourCc == kFourCcGc32 ? 6 : 5, pw, ph)) { Call(c, VFunc(img, 0x10), {img}); return 0; }
    for (size_t i = 0; i < tex.size(); ++i) Memory::Write8(px + static_cast<uint32_t>(i), tex[i]);
    Memory::Write16(img + 8, static_cast<uint16_t>(pic.w));
    Memory::Write16(img + 0xA, static_cast<uint16_t>(pic.h));
    return img;
}

// OPUA_PC_ART_DUMP=<dir>: every rebuilt picture as <dir>/<id hex>.rgba (u32 LE width, u32 LE height, straight RGBA), to
// compare with tools/pcart_gen's browser output.
void DumpPicture(uint32_t id, const Image& pic) {
    static const char* dir = std::getenv("OPUA_PC_ART_DUMP");
    if (!dir || pic.Empty()) return;
    char name[64];
    std::snprintf(name, sizeof name, "/%08X.rgba", id);
    if (FILE* f = std::fopen((std::string(dir) + name).c_str(), "wb")) {
        const uint32_t wh[2] = {static_cast<uint32_t>(pic.w), static_cast<uint32_t>(pic.h)};
        std::fwrite(wh, 4, 2, f);
        std::fwrite(pic.rgba.data(), 1, pic.rgba.size(), f);
        std::fclose(f);
    }
}

// Gives texture `tex` (a root) the image and releases our reference to it.
bool SetTextureImage(const CpuContext& c, uint32_t tex, uint32_t fourCc, Image sheet, std::vector<Button> buttons) {
    Live live{0, fourCc, std::move(sheet), std::move(buttons), {}};
    const Image pic = Compose(live);
    for (const Button& b : live.buttons) DumpPicture(b.art->id, Crop(pic, b.x, b.y, b.pic.w, b.pic.h));
    const uint32_t img = MakeImage(c, fourCc, pic);
    if (!img) return false;
    live.px = Memory::Read32(img + 0xC);
    live.texels = Encode(fourCc, pic);
    std::erase_if(g_live, [&](const Live& l) { return l.px == live.px; });
    g_live.push_back(std::move(live));
    if (Memory::Read32(img + 0xC) & 31)
        RT_LOG(RT_TAG_HLE) << "[opua] pc art: image pixels 0x" << std::hex << Memory::Read32(img + 0xC) << std::dec
                           << " not 32-byte aligned (SetupTexObj copies them)" << std::endl;
    Memory::Write8(tex + 0x3A, 1);  // one layer: SetupTexObj only ever sets 2, for the two-layer formats
    Call(c, VFunc(tex, 0x2C), {tex, img});
    Call(c, VFunc(img, 0x10), {img});
    return true;
}

struct Rect { int x, y, w, h; };
bool Overlap(const Rect& a, const Rect& b) { return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h; }

// An atlas the game just built: every child whose id has PC art gets its frame rebuilt.
void PatchAtlas(const CpuContext& c, uint32_t root) {
    if (!GuestPtr(root)) return;
    struct Frame { uint32_t child, rects; Rect r; const PcArtPic* art; };
    std::vector<Frame> frames;
    std::vector<Rect> used;
    std::map<uint32_t, Rect> childRect;  // every entry's first frame, for the pictures a recipe takes parts of
    int guard = 0;
    for (uint32_t ch = Memory::Read32(root + 0x24); GuestPtr(ch) && guard < 4096; ch = Memory::Read32(ch + 0x3C), ++guard) {
        const uint32_t bounds = Memory::Read32(ch + 0x1C);
        if (!GuestPtr(bounds)) continue;
        const uint32_t count = Memory::Read32(bounds), rects = Memory::Read32(bounds + 8);
        if (!GuestPtr(rects) || count == 0 || count > 64) continue;
        for (uint32_t k = 0; k < count; ++k) {
            const uint32_t q = rects + k * 8;
            used.push_back({static_cast<int16_t>(Memory::Read16(q)), static_cast<int16_t>(Memory::Read16(q + 2)),
                            static_cast<int16_t>(Memory::Read16(q + 4)), static_cast<int16_t>(Memory::Read16(q + 6))});
        }
        childRect[Memory::Read32(ch + 8)] = used[used.size() - count];
        if (const PcArtPic* art = FindArt(Memory::Read32(ch + 8), true)) frames.push_back({ch, rects, used[used.size() - count], art});
    }
    static const bool trace = std::getenv("OPUA_TRACE_PC_ART") != nullptr;
    if (trace) {
        const uint32_t first = Memory::Read32(root + 0x24);
        RT_LOG(RT_TAG_HLE) << "[opua] pc art: LoadAltx root 0x" << std::hex << root << " key 0x" << Memory::Read32(root + 8)
                           << " first child 0x" << first << " key 0x" << (GuestPtr(first) ? Memory::Read32(first + 8) : 0) << std::dec
                           << " children " << guard << " matched " << frames.size() << std::endl;
    }
    if (frames.empty()) return;
    const uint32_t img = Memory::Read32(root + 0x20);
    Image sheet;
    uint32_t fourCc = 0;
    if (!DecodeImage(c, img, sheet, fourCc)) {
        RT_LOG(RT_TAG_HLE) << "[opua] pc art: atlas 0x" << std::hex << Memory::Read32(frames[0].child + 8) << " sheet image 0x" << img
                           << " FourCC 0x" << fourCc << std::dec << " not decoded, kept" << std::endl;
        return;
    }
    const Image orig = sheet;
    struct Placed { Frame f; Image pic; Rect r; };
    std::vector<Placed> placed;
    for (const Frame& f : frames) {
        if (f.r.w != f.art->srcW || f.r.h != f.art->srcH) {
            RT_LOG(RT_TAG_HLE) << "[opua] pc art: 0x" << std::hex << f.art->id << std::dec << " (" << f.art->note << ") frame "
                               << f.r.w << "x" << f.r.h << " differs from " << f.art->srcW << "x" << f.art->srcH << ", kept" << std::endl;
            continue;
        }
        // The picture itself, then the other pictures of the recipe (PlayGuides: the Hold panel, the caption letters),
        // cut from the game's sheet before anything is rebuilt.
        std::vector<Image> crops{Crop(orig, f.r.x, f.r.y, f.r.w, f.r.h)};
        bool ok = true;
        for (uint32_t k = 0; k < f.art->srcCount; ++k) {
            auto it = childRect.find(f.art->srcIds[k]);
            if (it == childRect.end()) { ok = false; break; }
            crops.push_back(Crop(orig, it->second.x, it->second.y, it->second.w, it->second.h));
        }
        if (!ok) {
            RT_LOG(RT_TAG_HLE) << "[opua] pc art: 0x" << std::hex << f.art->id << std::dec << " (" << f.art->note << ") a source picture is not in this atlas, kept" << std::endl;
            continue;
        }
        std::vector<const Image*> srcs;
        for (const Image& im : crops) srcs.push_back(&im);
        placed.push_back({f, ReplayArt(*f.art, srcs), f.r});
    }
    if (placed.empty()) return;
    // Every rebuilt frame's old area is cleared; a picture that fits its old rect is centred in it (the rect stays),
    // a bigger one goes into free transparent space, else into new rows below the sheet.
    for (const Placed& p : placed)
        for (int y = 0; y < p.r.h; ++y) for (int x = 0; x < p.r.w; ++x)
            if (p.r.x + x < sheet.w && p.r.y + y < sheet.h) std::memset(sheet.At(p.r.x + x, p.r.y + y), 0, 4);
    int grow = 0, shelfX = 0, shelfH = 0;
    auto freeAt = [&](const Rect& r) {
        if (r.x < 0 || r.y < 0 || r.x + r.w > sheet.w || r.y + r.h > sheet.h) return false;
        const Rect m{r.x - 1, r.y - 1, r.w + 2, r.h + 2};
        for (const Rect& u : used) if (Overlap(m, u)) return false;
        for (int y = 0; y < r.h; ++y) for (int x = 0; x < r.w; ++x) if (orig.At(r.x + x, r.y + y)[3]) return false;
        return true;
    };
    for (Placed& p : placed) {
        if (p.f.art->shrink && p.pic.w <= p.r.w && p.pic.h <= p.r.h) {
            // The frame rect takes the picture's size, at the old rect's corner (copied in below).
            p.r = Rect{p.r.x, p.r.y, p.pic.w, p.pic.h};
            continue;
        }
        if (p.pic.w <= p.r.w && p.pic.h <= p.r.h) {
            const int ox = p.r.x + (p.r.w - p.pic.w) / 2, oy = p.r.y + (p.r.h - p.pic.h) / 2;
            for (int y = 0; y < p.pic.h; ++y) for (int x = 0; x < p.pic.w; ++x) std::memcpy(sheet.At(ox + x, oy + y), p.pic.At(x, y), 4);
            continue;
        }
        Rect r{0, 0, p.pic.w, p.pic.h};
        bool found = false;
        for (int y = 0; y + r.h <= orig.h && !found; y += 2)
            for (int x = 0; x + r.w <= orig.w && !found; x += 2) { r.x = x; r.y = y; found = freeAt(r); }
        if (!found) {
            if (shelfX + r.w + 1 > orig.w) { grow += shelfH + 1; shelfX = 0; shelfH = 0; }
            r.x = shelfX; r.y = orig.h + 1 + grow;
            shelfX += r.w + 1; shelfH = std::max(shelfH, r.h);
        }
        used.push_back(r);
        p.r = r;
    }
    const int newH = orig.h + (shelfH ? 1 + grow + shelfH : 0);
    if (newH > 1024) { RT_LOG(RT_TAG_HLE) << "[opua] pc art: atlas too tall (" << newH << "), kept" << std::endl; return; }
    if (newH != sheet.h) {
        Image t = Image::Make(sheet.w, newH);
        std::memcpy(t.rgba.data(), sheet.rgba.data(), sheet.rgba.size());
        sheet = std::move(t);
    }
    for (const Placed& p : placed) {
        if (p.r.x == p.f.r.x && p.r.y == p.f.r.y && p.r.w == p.f.r.w && p.r.h == p.f.r.h) continue;
        for (int y = 0; y < p.pic.h; ++y) for (int x = 0; x < p.pic.w; ++x) std::memcpy(sheet.At(p.r.x + x, p.r.y + y), p.pic.At(x, y), 4);
    }
    std::vector<Button> buttons;
    for (const Placed& p : placed) {
        const bool centred = p.r.x == p.f.r.x && p.r.y == p.f.r.y && p.r.w == p.f.r.w && p.r.h == p.f.r.h;
        buttons.push_back({p.f.art, p.r.x + (centred ? (p.r.w - p.pic.w) / 2 : 0), p.r.y + (centred ? (p.r.h - p.pic.h) / 2 : 0), p.pic});
    }
    if (!SetTextureImage(c, root, kFourCcG5a3, sheet, std::move(buttons))) {
        RT_LOG(RT_TAG_HLE) << "[opua] pc art: no memory for a " << sheet.w << "x" << sheet.h << " sheet, kept the game's art" << std::endl;
        return;
    }
    for (const Placed& p : placed) {
        if (p.r.x != p.f.r.x || p.r.y != p.f.r.y || p.r.w != p.f.r.w || p.r.h != p.f.r.h) {
            Memory::Write16(p.f.rects, static_cast<uint16_t>(p.r.x));
            Memory::Write16(p.f.rects + 2, static_cast<uint16_t>(p.r.y));
            Memory::Write16(p.f.rects + 4, static_cast<uint16_t>(p.r.w));
            Memory::Write16(p.f.rects + 6, static_cast<uint16_t>(p.r.h));
        }
        RT_LOG(RT_TAG_HLE) << "[opua] pc art: 0x" << std::hex << p.f.art->id << std::dec << " (" << p.f.art->note << ") "
                           << p.pic.w << "x" << p.pic.h << " at " << p.r.x << "," << p.r.y << std::endl;
    }
    RT_LOG(RT_TAG_HLE) << "[opua] pc art: atlas sheet " << orig.w << "x" << orig.h << " -> " << sheet.w << "x" << sheet.h
                       << " G5A3, " << placed.size() << " frame(s)" << std::endl;
}

// A standalone ALIG texture LoadById just built (or found): the PC picture through SetImage.
void PatchAlig(const CpuContext& c, uint32_t tex, const PcArtPic& art) {
    if (!GuestPtr(tex)) return;
    Image src;
    uint32_t fourCc = 0;
    if (!DecodeImage(c, Memory::Read32(tex + 0x20), src, fourCc) || fourCc == kFourCcGc32) return;  // GC32: done already
    if (src.w != art.srcW || src.h != art.srcH) {
        RT_LOG(RT_TAG_HLE) << "[opua] pc art: 0x" << std::hex << art.id << std::dec << " (" << art.note << ") size differs, kept" << std::endl;
        return;
    }
    const Image pic = ReplayArt(art, {&src});
    if (SetTextureImage(c, tex, kFourCcGc32, pic, {{&art, 0, 0, pic}}))
        RT_LOG(RT_TAG_HLE) << "[opua] pc art: 0x" << std::hex << art.id << std::dec << " (" << art.note << ") " << pic.w << "x" << pic.h << std::endl;
}

bool Enabled() {
    static const bool sw = OpuaHleEnabled("OPUA_HLE_PC_ART");
    return sw && !ButtonIcons::GameArt();
}

}  // namespace

// Once per game frame (KPADRead): draws every picture again when what it shows changed.
void OpuaPcArt_Update() {
    static uint32_t drawn = 0;
    const uint32_t now = ButtonIcons::Generation();
    if (now == drawn) return;
    drawn = now;
    int written = 0;
    std::erase_if(g_live, [&](Live& live) {
        const uint32_t size = static_cast<uint32_t>(live.texels.size());
        uint8_t* memory = Memory::GetPointer(live.px, size);
        if (!memory || std::memcmp(memory, live.texels.data(), size) != 0) return true;  // freed and used for something else
        std::vector<uint8_t> tex = Encode(live.fourCc, Compose(live));
        if (tex == live.texels) return false;
        std::memcpy(memory, tex.data(), size);
        GxNotifyGuestRamDmaWrite(live.px, size);
        live.texels = std::move(tex);
        ++written;
        return false;
    });
    const std::string device = ButtonIcons::PromptDevice();
    RT_LOG(RT_TAG_HLE) << "[opua] button art: " << (device.empty() ? "keyboard" : device) << ", " << written << " of " << g_live.size() << " sheets redrawn" << std::endl;
}

extern "C" void OpuaPcArt_LoadAltx(CpuContext* ctx) {
    const CpuContext c = *ctx;
    GuestFunctions::NextTranslation(kLoadAltx)(ctx);
    if (std::getenv("OPUA_TRACE_PC_ART")) RT_LOG(RT_TAG_HLE) << "[opua] pc art: LoadAltx -> 0x" << std::hex << ctx->gpr[3] << std::dec << std::endl;
    if (!Enabled()) return;
    try { PatchAtlas(c, ctx->gpr[3]); } catch (...) {}
}
REGISTER_NATIVE_WRAPPER_AS(0x80269D5C, OpuaPcArt_LoadAltx, "OpuaPcArt_LoadAltx");

// Tutorial page 1 "(Hold Down) Dash" (WindowTutorial::LayoutPage01Dash 800dca0c, event 10002 TutorialShow(1)) draws the
// C icon 0xA006A4 twice, on the sprites at r4+0x28 and r4+0x34, for the game's double tap and hold. The PC dash is
// one held Shift (wiimote_opua.cpp sends the double tap itself), while a Shift tap dodges, so the second icon is hidden
// after the page is laid out: sprite object = *(r4+0x34), its first word the draw object whose vt+0xE4 is the
// SetVisible the layout calls with 1.
extern "C" void OpuaPcArt_TutorialDash(CpuContext* ctx) {
    const uint32_t self = ctx->gpr[4];  // r3 = the window, r4 = the page's sprite set (r31 in 800dca34)
    const CpuContext c = *ctx;
    GuestFunctions::NextTranslation(MKW_GADDR(800DCA0C))(ctx);
    if (!Enabled() || !GuestPtr(self)) return;
    try {
        const uint32_t spr = Memory::Read32(self + 0x34);
        const uint32_t obj = GuestPtr(spr) ? Memory::Read32(spr) : 0;
        if (!GuestPtr(obj)) return;
        Call(c, VFunc(obj, 0xE4), {obj, 0});
        RT_LOG(RT_TAG_HLE) << "[opua] pc art: tutorial dash page shows one key (second C icon hidden)" << std::endl;
    } catch (...) {}
}
REGISTER_NATIVE_WRAPPER_AS(0x800DCA0C, OpuaPcArt_TutorialDash, "OpuaPcArt_TutorialDash");

// Break Shot command rows (WindowStatus::SetCommandIcons(type, sprites[5], atlasVariant) 800bdb4c): type 7 sets the
// sprites to C, +, A and type 8 to C, +, shake (0xA0002A, 0xA0002E / 0xA009E8, 0xA00029 / 0xA009E4 / 0xA0002C /
// 0xA009E6), then lays them out and shows them. The PC scheme does these two moves with one key each (Q: the macro
// C, then C + A; R: C, then C + shake), so the "+" and the second icon are hidden; 0xA0002A is drawn as Q, and for
// type 8 the first sprite takes 0xA009E9 (a Break Shot frame the game never loads, drawn as R). Sprite calls as the
// function makes them: sprite vt+0x54 SetTexture(sprite, id, 0) (vtable at sprite+4); *sprite = its draw object,
// vt+0xE4 SetVisible(obj, on).
extern "C" void OpuaPcArt_SetCommandIcons(CpuContext* ctx) {
    const uint32_t type = ctx->gpr[3], sprites = ctx->gpr[4];
    const CpuContext c = *ctx;
    GuestFunctions::NextTranslation(MKW_GADDR(800BDB4C))(ctx);
    if ((type != 7 && type != 8) || !Enabled() || !GuestPtr(sprites)) return;
    try {
        for (uint32_t k = 1; k <= 2; ++k) {
            const uint32_t spr = Memory::Read32(sprites + k * 4), obj = GuestPtr(spr) ? Memory::Read32(spr) : 0;
            if (GuestPtr(obj)) Call(c, VFunc(obj, 0xE4), {obj, 0});
        }
        if (type == 8) {
            const uint32_t spr = Memory::Read32(sprites);
            if (GuestPtr(spr)) Call(c, VFunc(spr, 0x54), {spr, 0xA009E9u, 0});
        }
    } catch (...) {}
}
REGISTER_NATIVE_WRAPPER_AS(0x800BDB4C, OpuaPcArt_SetCommandIcons, "OpuaPcArt_SetCommandIcons");

extern "C" void OpuaPcArt_LoadById(CpuContext* ctx) {
    const uint32_t id = ctx->gpr[3];
    const CpuContext c = *ctx;
    GuestFunctions::NextTranslation(kLoadById)(ctx);
    if (!Enabled()) return;
    if (const PcArtPic* art = FindArt(id, false)) {
        try { PatchAlig(c, ctx->gpr[3], *art); } catch (...) {}
    }
}
REGISTER_NATIVE_WRAPPER_AS(0x80268918, OpuaPcArt_LoadById, "OpuaPcArt_LoadById");
