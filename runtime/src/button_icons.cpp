// button_icons.cpp - pictures and names of keys, mouse buttons and gamepad inputs (see button_icons.h).
#include "button_icons.h"

#include "runtime_config.h"
#include "runtime_log.h"

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_keycode.h>
// Aurora's PNG reader.
#include <../lib/gfx/png_io.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cwctype>
#include <iterator>
#include <mutex>
#include <unordered_map>

namespace ButtonIcons {
namespace {

#include "button_icons.inc"

using InputMapping::HostInput;
using Kind = HostInput::Kind;

constexpr float kCapUnits = 54.0f;

struct Loaded {
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> rgba;  // straight alpha
    std::unordered_map<std::string_view, Icon> icons;
};
const Loaded& Get()
{
    static const Loaded loaded = [] {
        Loaded l;
        const auto image = aurora::gfx::png::parse_png_bytes({kIconSheet, std::size(kIconSheet)});
        if (!image || image->data.size() != static_cast<size_t>(image->width) * image->height * 4) {
            RT_LOG(RT_TAG_GX) << "button icons: the sheet could not be read" << std::endl;
            return l;
        }
        l.width = image->width;
        l.height = image->height;
        l.rgba.assign(image->data.data(), image->data.data() + image->data.size());
        for (const IconPlace& p : kIconPlaces) l.icons.emplace(p.name, Icon{p.x, p.y, p.w, p.h});
        return l;
    }();
    return loaded;
}

std::string KeyName(HostInput input)
{
    const SDL_Keycode key = SDL_GetKeyFromScancode(static_cast<SDL_Scancode>(input.code), SDL_KMOD_NONE, false);
    const std::string scancode = InputMapping::InputName(input);
    const auto character = [](uint32_t code) { char name[16]; std::snprintf(name, sizeof(name), "Char %04X", code); return std::string(name); };
    // What the key types on this keyboard: Z on a QWERTZ keyboard where a QWERTY one has Y.
    if (scancode.rfind("Keypad", 0) != 0 && key > 0x20 && key != 0x7F && (key & (SDLK_SCANCODE_MASK | SDLK_EXTENDED_MASK)) == 0) {
        uint32_t upper = key;
        if ((key >= 'a' && key <= 'z') || (key >= 0xE0 && key <= 0xFE && key != 0xF7)) upper = key - 0x20;
        else if (key >= 0x100 && key < 0x10000) upper = static_cast<uint32_t>(std::towupper(static_cast<wint_t>(key)));
        for (const uint32_t code : {upper, static_cast<uint32_t>(key)}) if (std::string name = character(code); Find(name)) return name;
    }
    if (std::string name = "Key " + scancode; Find(name)) return name;
    if (scancode.size() == 1) return character(static_cast<unsigned char>(scancode[0]));
    return "Key";
}

std::mutex g_mutex;
std::string g_setting;
std::atomic<uint32_t> g_generation{0};

} // namespace

const Icon* Find(std::string_view name)
{
    const auto& icons = Get().icons;
    const auto it = icons.find(name);
    return it != icons.end() ? &it->second : nullptr;
}

std::string Name(std::string_view device, HostInput input, bool wholeStick)
{
    if (!input) return "none";
    if (input.kind == Kind::Key) return KeyName(input);
    std::string part = InputMapping::InputName(input);
    if (!input.Pad()) return part;
    if (wholeStick && input.kind == Kind::PadAxis) part = input.code == SDL_GAMEPAD_AXIS_LEFTX || input.code == SDL_GAMEPAD_AXIS_LEFTY ? "leftstick*" : "rightstick*";
    // From the model to its family to the pictures all pads share.
    std::vector<std::string> families{std::string(device)};
    if (device == "switchleft" || device == "switchright") families.push_back("switchmini");
    for (const char* family : {"xbox", "ps", "switch"}) if (device.starts_with(family)) families.push_back(family);
    families.push_back("pad");
    for (const std::string& f : families) if (std::string name = f + " " + part; Find(name)) return name;
    return "none";
}

std::string Label(std::string_view device, HostInput input)
{
    if (!input) return "";
    if (input.kind == Kind::Key) {
        const char* name = SDL_GetKeyName(SDL_GetKeyFromScancode(static_cast<SDL_Scancode>(input.code), SDL_KMOD_NONE, false));
        return name != nullptr && *name != '\0' ? name : InputMapping::InputName(input);
    }
    if (!input.Pad()) return InputMapping::InputName(input);
    // Inputs whose name on the pad says more than their place.
    struct Named { std::string_view style; int code; const char* name; };
    static constexpr Named kNames[] = {
        {"xbox", SDL_GAMEPAD_BUTTON_SOUTH, "A"}, {"xbox", SDL_GAMEPAD_BUTTON_EAST, "B"}, {"xbox", SDL_GAMEPAD_BUTTON_WEST, "X"}, {"xbox", SDL_GAMEPAD_BUTTON_NORTH, "Y"},
        {"xbox360", SDL_GAMEPAD_BUTTON_BACK, "Back"}, {"xbox360", SDL_GAMEPAD_BUTTON_START, "Start"},
        {"xbox", SDL_GAMEPAD_BUTTON_BACK, "View"}, {"xbox", SDL_GAMEPAD_BUTTON_START, "Menu"},
        {"xbox", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, "LB"}, {"xbox", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "RB"},
        {"ps", SDL_GAMEPAD_BUTTON_SOUTH, "Cross"}, {"ps", SDL_GAMEPAD_BUTTON_EAST, "Circle"}, {"ps", SDL_GAMEPAD_BUTTON_WEST, "Square"}, {"ps", SDL_GAMEPAD_BUTTON_NORTH, "Triangle"},
        {"ps3", SDL_GAMEPAD_BUTTON_BACK, "Select"}, {"ps3", SDL_GAMEPAD_BUTTON_START, "Start"}, {"ps4", SDL_GAMEPAD_BUTTON_BACK, "Share"}, {"ps5", SDL_GAMEPAD_BUTTON_BACK, "Create"},
        {"ps", SDL_GAMEPAD_BUTTON_START, "Options"}, {"ps", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, "L1"}, {"ps", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "R1"},
        {"ps", SDL_GAMEPAD_BUTTON_GUIDE, "PS button"},
        {"gc", SDL_GAMEPAD_BUTTON_SOUTH, "A"}, {"gc", SDL_GAMEPAD_BUTTON_WEST, "B"}, {"gc", SDL_GAMEPAD_BUTTON_EAST, "X"}, {"gc", SDL_GAMEPAD_BUTTON_NORTH, "Y"},
        {"gc", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "Z"}, {"gc", SDL_GAMEPAD_BUTTON_BACK, "Z"},
        {"switchleft", SDL_GAMEPAD_BUTTON_SOUTH, "Lower button"}, {"switchleft", SDL_GAMEPAD_BUTTON_EAST, "Right button"},
        {"switchleft", SDL_GAMEPAD_BUTTON_WEST, "Left button"}, {"switchleft", SDL_GAMEPAD_BUTTON_NORTH, "Upper button"},
        {"switchleft", SDL_GAMEPAD_BUTTON_START, "Minus"}, {"switchleft", SDL_GAMEPAD_BUTTON_GUIDE, "Capture"},
        {"switchleft", SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, "L"}, {"switchleft", SDL_GAMEPAD_BUTTON_LEFT_PADDLE2, "ZL"},
        {"switchright", SDL_GAMEPAD_BUTTON_SOUTH, "A"}, {"switchright", SDL_GAMEPAD_BUTTON_EAST, "X"},
        {"switchright", SDL_GAMEPAD_BUTTON_WEST, "B"}, {"switchright", SDL_GAMEPAD_BUTTON_NORTH, "Y"},
        {"switchright", SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, "R"}, {"switchright", SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2, "ZR"},
        {"switchleft", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, "SL"}, {"switchleft", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "SR"},
        {"switchright", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, "SL"}, {"switchright", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "SR"},
        {"switchleft", SDL_GAMEPAD_BUTTON_LEFT_STICK, "Stick press"}, {"switchright", SDL_GAMEPAD_BUTTON_LEFT_STICK, "Stick press"},
        {"switch2", SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, "GR"}, {"switch2", SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, "GL"},
        {"switchpair", SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, "Right SR"}, {"switchpair", SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, "Left SL"},
        {"switchpair", SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2, "Right SL"}, {"switchpair", SDL_GAMEPAD_BUTTON_LEFT_PADDLE2, "Left SR"},
        {"switch", SDL_GAMEPAD_BUTTON_SOUTH, "B"}, {"switch", SDL_GAMEPAD_BUTTON_EAST, "A"}, {"switch", SDL_GAMEPAD_BUTTON_WEST, "Y"}, {"switch", SDL_GAMEPAD_BUTTON_NORTH, "X"},
        {"switch", SDL_GAMEPAD_BUTTON_BACK, "Minus"}, {"switch", SDL_GAMEPAD_BUTTON_START, "Plus"}, {"switch", SDL_GAMEPAD_BUTTON_GUIDE, "Home"},
        {"switch", SDL_GAMEPAD_BUTTON_MISC1, "Capture"}, {"switch", SDL_GAMEPAD_BUTTON_MISC2, "C"},
        {"switch", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, "L"}, {"switch", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "R"},
        {"steam1", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, "LB"}, {"steam1", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "RB"},
        {"steam2", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, "L1"}, {"steam2", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "R1"},
        {"steam1", SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, "Right grip"}, {"steam1", SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, "Left grip"},
        {"steam1", SDL_GAMEPAD_BUTTON_RIGHT_STICK, "Right trackpad press"},
        {"steam1", SDL_GAMEPAD_BUTTON_DPAD_UP, "Left trackpad up"}, {"steam1", SDL_GAMEPAD_BUTTON_DPAD_DOWN, "Left trackpad down"},
        {"steam1", SDL_GAMEPAD_BUTTON_DPAD_LEFT, "Left trackpad left"}, {"steam1", SDL_GAMEPAD_BUTTON_DPAD_RIGHT, "Left trackpad right"},
        {"steam2", SDL_GAMEPAD_BUTTON_BACK, "View"}, {"steam2", SDL_GAMEPAD_BUTTON_START, "Menu"}, {"steam2", SDL_GAMEPAD_BUTTON_MISC1, "Quick access"},
        {"steam2", SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, "R4"}, {"steam2", SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, "L4"},
        {"steam2", SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2, "R5"}, {"steam2", SDL_GAMEPAD_BUTTON_LEFT_PADDLE2, "L5"},
        {"steam2", SDL_GAMEPAD_BUTTON_TOUCHPAD, "Left trackpad press"}, {"steam2", SDL_GAMEPAD_BUTTON_MISC2, "Right trackpad press"},
        {"steam", SDL_GAMEPAD_BUTTON_SOUTH, "A"}, {"steam", SDL_GAMEPAD_BUTTON_EAST, "B"}, {"steam", SDL_GAMEPAD_BUTTON_WEST, "X"}, {"steam", SDL_GAMEPAD_BUTTON_NORTH, "Y"},
        {"steam", SDL_GAMEPAD_BUTTON_GUIDE, "Steam"},
        {"", SDL_GAMEPAD_BUTTON_BACK, "Back"}, {"", SDL_GAMEPAD_BUTTON_GUIDE, "Guide"}, {"", SDL_GAMEPAD_BUTTON_START, "Start"},
        {"", SDL_GAMEPAD_BUTTON_LEFT_STICK, "Left stick press"}, {"", SDL_GAMEPAD_BUTTON_RIGHT_STICK, "Right stick press"},
        {"", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, "Left shoulder"}, {"", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "Right shoulder"},
        {"", SDL_GAMEPAD_BUTTON_DPAD_UP, "D-pad up"}, {"", SDL_GAMEPAD_BUTTON_DPAD_DOWN, "D-pad down"},
        {"", SDL_GAMEPAD_BUTTON_DPAD_LEFT, "D-pad left"}, {"", SDL_GAMEPAD_BUTTON_DPAD_RIGHT, "D-pad right"}, {"", SDL_GAMEPAD_BUTTON_TOUCHPAD, "Touchpad press"},
    };
    const std::string_view brand = device.starts_with("xbox") ? "xbox" : device.starts_with("ps") ? "ps" : device.starts_with("switch") ? "switch"
                                 : device.starts_with("steam") ? "steam" : device;
    if (input.kind == Kind::PadButton) {
        for (const std::string_view wanted : {device, brand, std::string_view{}}) {
            for (const Named& named : kNames) if (named.style == wanted && named.code == input.code) return named.name;
        }
        return InputMapping::InputName(input);
    }
    const bool ps = brand == "ps" || device == "steam2", nintendo = brand == "switch", pad = device == "steam1";
    switch (input.code) {
    case SDL_GAMEPAD_AXIS_LEFT_TRIGGER: return ps ? "L2" : nintendo ? "ZL" : device == "gc" ? "L" : brand == "xbox" || device == "steam1" ? "LT" : "Left trigger";
    case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER: return ps ? "R2" : nintendo ? "ZR" : device == "gc" ? "R" : brand == "xbox" || device == "steam1" ? "RT" : "Right trigger";
    case SDL_GAMEPAD_AXIS_LEFTX: return input.negative ? "Left stick left" : "Left stick right";
    case SDL_GAMEPAD_AXIS_LEFTY: return input.negative ? "Left stick up" : "Left stick down";
    case SDL_GAMEPAD_AXIS_RIGHTX: return std::string(pad ? "Right trackpad " : "Right stick ") + (input.negative ? "left" : "right");
    case SDL_GAMEPAD_AXIS_RIGHTY: return std::string(pad ? "Right trackpad " : "Right stick ") + (input.negative ? "up" : "down");
    default: return InputMapping::InputName(input);
    }
}

float Width(std::string_view name, float capHeight)
{
    const Icon* icon = Find(name);
    return icon ? (icon->w / kIconScale - 2 * kIconMargin) * capHeight / kCapUnits : 0;
}
float Height(std::string_view name, float capHeight)
{
    const Icon* icon = Find(name);
    return icon ? (icon->h / kIconScale - 2 * kIconMargin) * capHeight / kCapUnits : 0;
}

void Draw(uint8_t* rgba, int width, int height, std::string_view name, float cx, float cy, float capHeight)
{
    const Icon* icon = Find(name);
    if (!icon || capHeight <= 0) return;
    const Loaded& sheet = Get();
    const float step = kIconScale * kCapUnits / capHeight;  // sheet pixels per target pixel
    const float left = cx - icon->w / step / 2, top = cy - icon->h / step / 2;
    // Average of the sheet over a target pixel, on premultiplied colour.
    for (int y = std::max(0, static_cast<int>(std::floor(top))); y < std::min(height, static_cast<int>(std::ceil(top + icon->h / step))); ++y) {
        for (int x = std::max(0, static_cast<int>(std::floor(left))); x < std::min(width, static_cast<int>(std::ceil(left + icon->w / step))); ++x) {
            const float x0 = (x - left) * step, y0 = (y - top) * step, x1 = x0 + step, y1 = y0 + step;
            float sum[4] = {};
            for (int sy = std::max(0, static_cast<int>(std::floor(y0))); sy < std::min<int>(icon->h, static_cast<int>(std::ceil(y1))); ++sy) {
                const float wy = std::min<float>(sy + 1, y1) - std::max<float>(sy, y0);
                for (int sx = std::max(0, static_cast<int>(std::floor(x0))); sx < std::min<int>(icon->w, static_cast<int>(std::ceil(x1))); ++sx) {
                    const uint8_t* s = &sheet.rgba[(static_cast<size_t>(icon->y + sy) * sheet.width + icon->x + sx) * 4];
                    const float weight = wy * (std::min<float>(sx + 1, x1) - std::max<float>(sx, x0)), alpha = s[3] * weight;
                    for (int c = 0; c < 3; ++c) sum[c] += s[c] * alpha;
                    sum[3] += alpha;
                }
            }
            const float a = sum[3] / (255.0f * step * step);
            if (a <= 0.002f) continue;
            uint8_t* d = &rgba[(static_cast<size_t>(y) * width + x) * 4];
            const float da = d[3] / 255.0f, oa = a + da * (1 - a);
            for (int c = 0; c < 3; ++c) d[c] = static_cast<uint8_t>(std::clamp((sum[c] / sum[3] * a + d[c] * da * (1 - a)) / oa + 0.5f, 0.0f, 255.0f));
            d[3] = static_cast<uint8_t>(std::clamp(oa * 255.0f + 0.5f, 0.0f, 255.0f));
        }
    }
}

void DrawRow(uint8_t* rgba, int width, int height, std::span<const std::string> names, float x, float y, float w, float h, float capHeight, float gap, int align)
{
    if (names.empty()) return;
    float total = gap * static_cast<float>(names.size() - 1), tall = 0;
    for (const std::string& name : names) { total += Width(name, capHeight); tall = std::max(tall, Height(name, capHeight)); }
    const float fit = std::min({1.0f, w / std::max(1.0f, total), h / std::max(1.0f, tall)});
    capHeight *= fit; gap *= fit; total *= fit;
    float at = align < 0 ? x : align > 0 ? x + w - total : x + (w - total) / 2;
    for (const std::string& name : names) {
        const float wide = Width(name, capHeight);
        Draw(rgba, width, height, name, at + wide / 2, y + h / 2, capHeight);
        at += wide + gap;
    }
}

std::span<const uint8_t> Sheet(uint32_t& width, uint32_t& height)
{
    width = Get().width;
    height = Get().height;
    return Get().rgba;
}
float Margin() { return kIconMargin * kIconScale; }

std::string Setting()
{
    std::lock_guard lock(g_mutex);
    if (g_setting.empty()) g_setting = RuntimeConfigFile::Get().buttonIcons.value_or(RuntimeConfigFile::PcButtonArt(true) ? "auto" : "wii");
    return g_setting;
}

void SetSetting(const std::string& value)
{
    { std::lock_guard lock(g_mutex); g_setting = value; }
    RuntimeConfigFile::WriteSetting("game", "button_icons", RuntimeConfigFile::FormatString(value));
    ++g_generation;
}

bool GameArt() { return Setting() == "wii"; }

std::string PromptDevice()
{
    const std::string setting = Setting(), active = InputMapping::ActiveDevice();
    if (setting == "keyboard") return "";
    // A fixed family keeps the exact model where a pad of it is in use or connected.
    const auto family = [&](std::string_view prefix, const char* fallback) -> std::string {
        if (active.starts_with(prefix)) return active;
        for (const auto& pad : InputMapping::Pads()) if (std::string_view(pad.style).starts_with(prefix)) return pad.style;
        return fallback;
    };
    if (setting == "xbox") return family("xbox", "xbox");
    if (setting == "playstation") return family("ps", "ps5");
    if (setting == "switch") return family("switch", "switch");
    if (setting == "steam") return family("steam", "steam2");
    if (setting == "gamecube") return "gc";
    return active;
}

uint32_t Generation() { return g_generation.load() + InputMapping::Generation(); }

} // namespace ButtonIcons
