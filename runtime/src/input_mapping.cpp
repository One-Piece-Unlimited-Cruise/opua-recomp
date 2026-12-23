// input_mapping.cpp - bindings of the keyboard, the mouse and gamepads (see input_mapping.h).
#include "input_mapping.h"

#include "input_bindings.h"
#include "runtime_config.h"
#include "runtime_log.h"
#include "virtual_pads.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_scancode.h>
#include <SDL3/SDL_stdinc.h>

#include <algorithm>
#include <atomic>
#include <bitset>
#include <cmath>
#include <cstdlib>
#include <map>
#include <mutex>

namespace InputMapping {
namespace {

using Kind = HostInput::Kind;

constexpr const char* kMouseButtons[] = {"", "Mouse Left", "Mouse Middle", "Mouse Right", "Mouse Side 1", "Mouse Side 2"};
constexpr const char* kDirections[] = {"Up", "Down", "Left", "Right"};
constexpr int kWheelFrames = 3;          // a notch holds its action for 3 frames, then lets go for 3
constexpr float kDeadZone = 0.15f;       // a stick below this rests
constexpr float kPress = 0.5f, kLetGo = 0.35f;  // a stick or trigger as a button
constexpr int kAxisBound = 16384;        // half way: enough to bind it

bool IsTrigger(int axis) { return axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER; }

struct OpenPad {
    SDL_Gamepad* pad = nullptr;
    std::string style;
    bool touchSensors = false;  // MISC3-MISC6 are fingers on sticks and grips
    int triggerClick[2] = {SDL_GAMEPAD_BUTTON_INVALID, SDL_GAMEPAD_BUTTON_INVALID};  // the click at the end of L / R
    std::array<bool, SDL_GAMEPAD_BUTTON_COUNT> tapped{};
};

// One input that is down, and what it stands for since it went down.
struct Held {
    HostInput input;
    std::string device;
    uint32_t source = 0;        // the gamepad, 0 = keyboard, mouse or script
    float value = 1;
    bool down = true, fresh = true;
    std::vector<size_t> actions;
};

struct State {
    std::recursive_mutex mutex;
    bool started = false;
    std::map<std::string, std::vector<Slots>, std::less<>> bindings;
    std::map<uint32_t, OpenPad> pads;
    std::bitset<SDL_SCANCODE_COUNT> keys, tappedKeys;
    std::bitset<8> buttons, tappedButtons;
    std::array<int, 4> wheelQueue{};
    int wheelDirection = 0, wheelPulse = 0;
    MouseMotion motion;
    std::vector<Held> held;
    std::vector<ActionState> actions;
    std::string active;
    bool used = false;
} g;
std::atomic<uint32_t> g_generation{1};

std::string Section(std::string_view device) { return device.empty() ? "keyboard" : "gamepad_" + std::string(device); }

// Whether one input cannot serve both actions. Field and menu actions never meet. An "always" action is hidden by a field action
// with the same input, and in menus by a menu action, which matters only for those that menus need: the menu group and the
// movement (the first group). Two actions that share an input in the first layout are meant to.
bool Conflict(const std::vector<Slots>& defaults, size_t a, size_t b)
{
    const auto actions = Actions();
    if (actions[a].scope == actions[b].scope) return true;
    if (actions[a].scope != Scope::Always) std::swap(a, b);
    if (actions[a].scope != Scope::Always) return false;
    for (const HostInput input : defaults[a]) {
        if (input && std::find(defaults[b].begin(), defaults[b].end(), input) != defaults[b].end()) return false;
    }
    const std::string_view group = actions[a].group;
    return actions[b].scope == Scope::Field || group == actions[b].group || group == actions[0].group;
}

std::vector<Slots>& BindingsFor(std::string_view device)
{
    if (const auto it = g.bindings.find(device); it != g.bindings.end()) return it->second;
    const std::vector<Slots> defaults = Defaults(device);
    std::vector<Slots> bindings = defaults;
    const auto actions = Actions();
    const auto& config = RuntimeConfigFile::Get().inputBindings;
    if (const auto saved = config.find(Section(device)); saved != config.end()) {
        for (size_t a = 0; a < actions.size(); ++a) {
            const auto names = saved->second.find(actions[a].key);
            if (names == saved->second.end()) continue;
            bindings[a] = {};
            size_t slot = 0;
            for (const std::string& name : names->second) {
                const HostInput input = ParseInput(name, !device.empty());
                if (!input) {
                    RT_LOG(RT_TAG_CONFIG) << Section(device) << "." << actions[a].key << ": unknown input \"" << name << "\"" << std::endl;
                } else if (slot < kSlots) {
                    bindings[a][slot++] = input;
                }
            }
        }
        // An input given in the file leaves the first layout's place for it, as it would on the page.
        for (size_t a = 0; a < actions.size(); ++a) {
            if (!saved->second.contains(actions[a].key)) continue;
            for (size_t b = 0; b < actions.size(); ++b) {
                if (saved->second.contains(actions[b].key) || !Conflict(defaults, a, b)) continue;
                for (HostInput& input : bindings[b]) {
                    if (input && std::find(bindings[a].begin(), bindings[a].end(), input) != bindings[a].end()) input = {};
                }
            }
        }
    }
    return g.bindings.emplace(device, std::move(bindings)).first->second;
}

void Save(std::string_view device, size_t action)
{
    std::string value = "[";
    for (const HostInput input : BindingsFor(device)[action]) {
        if (!input) continue;
        if (value.size() > 1) value += ", ";
        value += RuntimeConfigFile::FormatString(InputName(input));
    }
    RuntimeConfigFile::WriteSetting(Section(device), Actions()[action].key, value + "]");
    ++g_generation;
}

constexpr Uint16 kNintendo = 0x057E, kValve = 0x28DE;

void Open(SDL_JoystickID id)
{
    if (id == 0 || g.pads.contains(id)) return;
    SDL_Gamepad* pad = SDL_OpenGamepad(id);
    if (pad == nullptr) return;
    OpenPad open{.pad = pad, .style = IconStyle(pad)};
    const Uint16 vendor = SDL_GetGamepadVendor(pad), product = SDL_GetGamepadProduct(pad);
    open.touchSensors = open.style == "steam2";
    if (vendor == kNintendo && product == 0x0337) {
        open.triggerClick[0] = SDL_GAMEPAD_BUTTON_MISC3;
        open.triggerClick[1] = SDL_GAMEPAD_BUTTON_MISC4;
    } else if (vendor == kNintendo && product == 0x2073) {
        open.triggerClick[0] = SDL_GAMEPAD_BUTTON_LEFT_SHOULDER;
        open.triggerClick[1] = SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER;
    }
    if (!g.used) g.active = open.style;
    const char* name = SDL_GetGamepadName(pad);
    RT_LOG(RT_TAG_HLE) << "controls: gamepad '" << (name != nullptr ? name : "?") << "' (" << open.style << ")" << std::endl;
    g.pads.emplace(id, std::move(open));
    ++g_generation;
}

void Close(SDL_JoystickID id)
{
    const auto it = g.pads.find(id);
    if (it == g.pads.end()) return;
    SDL_CloseGamepad(it->second.pad);
    const std::string style = it->second.style;
    g.pads.erase(it);
    if (g.active == style && std::none_of(g.pads.begin(), g.pads.end(), [&](const auto& p) { return p.second.style == style; })) {
        g.active = g.pads.empty() ? "" : g.pads.begin()->second.style;
    }
    ++g_generation;
}

// A trigger's own click counts as the trigger; a touch sensor as nothing.
HostInput FromButton(const OpenPad& pad, int button)
{
    if (pad.touchSensors && button >= SDL_GAMEPAD_BUTTON_MISC3 && button <= SDL_GAMEPAD_BUTTON_MISC6) return {};
    if (button == pad.triggerClick[0]) return Axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
    if (button == pad.triggerClick[1]) return Axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
    return Button(button);
}

void NoteUse(const std::string& device)
{
    if (g.used && g.active == device) return;
    const bool changed = g.active != device;
    g.used = true;
    g.active = device;
    if (changed) ++g_generation;
}

void Drop()
{
    g.keys.reset(); g.tappedKeys.reset();
    g.buttons.reset(); g.tappedButtons.reset();
    g.wheelQueue = {}; g.wheelPulse = 0;
    g.motion = {};
    for (auto& [id, pad] : g.pads) pad.tapped = {};
}

// Runs on the thread that pumps SDL events.
bool SDLCALL EventWatch(void*, SDL_Event* event)
{
    std::lock_guard lock(g.mutex);
    switch (event->type) {
    case SDL_EVENT_GAMEPAD_ADDED: Open(event->gdevice.which); return true;
    case SDL_EVENT_GAMEPAD_REMOVED: Close(event->gdevice.which); return true;
    case SDL_EVENT_KEYMAP_CHANGED: ++g_generation; return true;
    case SDL_EVENT_WINDOW_FOCUS_LOST: Drop(); return true;
    default: break;
    }
    if (InputBindings::InputBlocked()) { Drop(); return true; }  // the F10 page owns the input
    switch (event->type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        if (event->key.repeat || event->key.scancode <= SDL_SCANCODE_UNKNOWN || event->key.scancode >= SDL_SCANCODE_COUNT) break;
        g.keys.set(event->key.scancode, event->key.down);
        if (event->key.down) {
            g.tappedKeys.set(event->key.scancode);
            if (event->key.scancode != SDL_SCANCODE_F10) NoteUse("");  // a gamepad player opens the settings with it, too
        }
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event->button.button < 1 || event->button.button > 5) break;
        g.buttons.set(event->button.button, event->button.down);
        if (event->button.down) { g.tappedButtons.set(event->button.button); NoteUse(""); }
        break;
    case SDL_EVENT_MOUSE_MOTION:
        g.motion.dx += event->motion.xrel;
        g.motion.dy += event->motion.yrel;
        break;
    case SDL_EVENT_MOUSE_WHEEL: {
        const HostInput input = FromEvent(*event);
        if (!input) break;
        const float turned = input.code == Up || input.code == Down ? event->wheel.y : event->wheel.x;
        g.wheelQueue[input.code ^ 1] = 0;  // turning back drops what is still queued the other way
        g.wheelQueue[input.code] = std::min(g.wheelQueue[input.code] + std::max(1, static_cast<int>(std::lround(std::fabs(turned)))), 8);
        NoteUse("");
        break;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        if (const auto pad = g.pads.find(event->gbutton.which); pad != g.pads.end() && FromButton(pad->second, event->gbutton.button)) {
            pad->second.tapped[event->gbutton.button] = true;
            NoteUse(pad->second.style);
        }
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (const auto pad = g.pads.find(event->gaxis.which); pad != g.pads.end() && std::abs(static_cast<int>(event->gaxis.value)) >= kAxisBound) {
            NoteUse(pad->second.style);
        }
        break;
    default: break;
    }
    return true;
}

void Start()
{
    if (g.started) return;
    g.started = true;
    VirtualPads::AttachFromEnvironment();
    if (!SDL_AddEventWatch(EventWatch, nullptr)) {
        RT_LOG(RT_TAG_HLE) << "controls: SDL_AddEventWatch failed: " << SDL_GetError() << std::endl;
    }
    int count = 0;
    if (SDL_JoystickID* ids = SDL_GetGamepads(&count)) {
        for (int i = 0; i < count; ++i) Open(ids[i]);
        SDL_free(ids);
    }
}

// The actions an input stands for in this scope: those of the scope itself, else those that hold everywhere.
std::vector<size_t> Resolve(const std::string& device, HostInput input, Scope scope)
{
    const auto actions = Actions();
    const auto& bindings = BindingsFor(device);
    std::vector<size_t> own, always;
    for (size_t a = 0; a < actions.size(); ++a) {
        if (std::find(bindings[a].begin(), bindings[a].end(), input) == bindings[a].end()) continue;
        if (actions[a].scope == scope) own.push_back(a);
        else if (actions[a].scope == Scope::Always) always.push_back(a);
    }
    return own.empty() ? always : own;
}

void Note(const std::string& device, uint32_t source, HostInput input, float value, Scope scope)
{
    const auto it = std::find_if(g.held.begin(), g.held.end(), [&](const Held& h) { return h.source == source && h.input == input; });
    if (it != g.held.end()) {
        it->value = value;
        it->down = true;
        it->fresh = false;
        return;
    }
    g.held.push_back({.input = input, .device = device, .source = source, .value = value, .actions = Resolve(device, input, scope)});
}

} // namespace

std::vector<Slots> Defaults(std::string_view device)
{
    std::vector<Slots> bindings;
    for (const ActionInfo& action : Actions()) bindings.push_back(device.empty() ? action.keyboard : action.pad);
    if (!device.empty()) AdjustPadDefaults(device, bindings);
    return bindings;
}

Slots Get(std::string_view device, size_t action)
{
    std::lock_guard lock(g.mutex);
    return BindingsFor(device)[action];
}

void Set(std::string_view device, size_t action, size_t slot, HostInput input)
{
    std::lock_guard lock(g.mutex);
    auto& bindings = BindingsFor(device);
    const auto actions = Actions();
    const std::vector<Slots> defaults = Defaults(device);
    for (size_t a = 0; input && a < actions.size(); ++a) {
        if (!Conflict(defaults, a, action)) continue;
        bool changed = false;
        for (size_t s = 0; s < kSlots; ++s) {
            if (bindings[a][s] != input || (a == action && s == slot)) continue;
            bindings[a][s] = {};
            changed = true;
        }
        if (changed && a != action) Save(device, a);
    }
    bindings[action][slot] = input;
    Save(device, action);
    RT_LOG(RT_TAG_HLE) << "controls: " << Section(device) << "." << actions[action].key << " = "
                       << (input ? InputName(input) : "nothing") << std::endl;
}

void RestoreDefaults(std::string_view device)
{
    std::lock_guard lock(g.mutex);
    BindingsFor(device) = Defaults(device);
    for (size_t a = 0; a < Actions().size(); ++a) Save(device, a);
}

std::string InputName(HostInput input)
{
    switch (input.kind) {
    case Kind::Key: {
        const char* name = SDL_GetScancodeName(static_cast<SDL_Scancode>(input.code));
        return name != nullptr && *name != '\0' ? name : "Key " + std::to_string(input.code);
    }
    case Kind::MouseButton: return kMouseButtons[input.code];
    case Kind::Wheel: return std::string("Wheel ") + kDirections[input.code];
    case Kind::PadButton: {
        const char* name = SDL_GetGamepadStringForButton(static_cast<SDL_GamepadButton>(input.code));
        return name != nullptr ? name : "button" + std::to_string(input.code);
    }
    case Kind::PadAxis: {
        const char* name = SDL_GetGamepadStringForAxis(static_cast<SDL_GamepadAxis>(input.code));
        const std::string text = name != nullptr ? name : "axis" + std::to_string(input.code);
        return IsTrigger(input.code) ? text : text + (input.negative ? "-" : "+");
    }
    case Kind::None: break;
    }
    return {};
}

HostInput ParseInput(std::string_view text, bool pad)
{
    std::string name{text};
    if (name.empty()) return {};
    if (pad) {
        if (const int button = SDL_GetGamepadButtonFromString(name.c_str()); button != SDL_GAMEPAD_BUTTON_INVALID) return Button(button);
        const bool negative = name.back() == '-';
        if (negative || name.back() == '+') name.pop_back();
        const int axis = SDL_GetGamepadAxisFromString(name.c_str());
        return axis != SDL_GAMEPAD_AXIS_INVALID ? Axis(axis, negative && !IsTrigger(axis)) : HostInput{};
    }
    for (int b = 1; b < static_cast<int>(std::size(kMouseButtons)); ++b) {
        if (SDL_strcasecmp(name.c_str(), kMouseButtons[b]) == 0) return Mouse(b);
    }
    for (int d = 0; d < 4; ++d) {
        if (SDL_strcasecmp(name.c_str(), InputName(Wheel(static_cast<Direction>(d))).c_str()) == 0) return Wheel(static_cast<Direction>(d));
    }
    if (const SDL_Scancode code = SDL_GetScancodeFromName(name.c_str()); code != SDL_SCANCODE_UNKNOWN) return Key(code);
    if (name.rfind("Key ", 0) == 0) {
        const int code = std::atoi(name.c_str() + 4);
        if (code > 0 && code < SDL_SCANCODE_COUNT) return Key(code);
    }
    return {};
}

HostInput FromEvent(const SDL_Event& event)
{
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
        if (!event.key.repeat && event.key.scancode > SDL_SCANCODE_UNKNOWN && event.key.scancode < SDL_SCANCODE_COUNT) return Key(event.key.scancode);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (event.button.button >= 1 && event.button.button <= 5) return Mouse(event.button.button);
        break;
    case SDL_EVENT_MOUSE_WHEEL: {
        const float flip = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0f : 1.0f;
        if (event.wheel.y != 0) return Wheel(event.wheel.y * flip > 0 ? Up : Down);
        if (event.wheel.x != 0) return Wheel(event.wheel.x * flip > 0 ? Right : Left);
        break;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
        std::lock_guard lock(g.mutex);
        const auto pad = g.pads.find(event.gbutton.which);
        return pad != g.pads.end() ? FromButton(pad->second, event.gbutton.button) : HostInput{};
    }
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (std::abs(static_cast<int>(event.gaxis.value)) >= kAxisBound) return Axis(event.gaxis.axis, event.gaxis.value < 0);
        break;
    default: break;
    }
    return {};
}

std::vector<Pad> Pads()
{
    std::lock_guard lock(g.mutex);
    std::vector<Pad> pads;
    for (const auto& [id, open] : g.pads) {
        const char* name = SDL_GetGamepadName(open.pad);
        pads.push_back({id, name != nullptr && *name != '\0' ? name : "Unknown controller", open.style});
    }
    return pads;
}

std::string IconStyle(SDL_Gamepad* pad)
{
    const Uint16 vendor = SDL_GetGamepadVendor(pad), product = SDL_GetGamepadProduct(pad);
    if (vendor == kNintendo && (product == 0x0337 || product == 0x2073)) return "gc";
    // SDL's driver reports the grip's GR and GL for a pair of Joy-Con 2, never SL and SR.
    if (vendor == kNintendo && (product == 0x2069 || product == 0x2068)) return "switch2";
    if (vendor == kValve) {
        // The first Steam Controller: wired, Bluetooth, wireless receiver.
        for (const Uint16 id : {0x1101, 0x1102, 0x1105, 0x1106, 0x1142, 0x1201, 0x1202}) if (product == id) return "steam1";
        if (product == 0x1205 || (product >= 0x1302 && product <= 0x1305)) return "steam2";
    }
    switch (SDL_GetGamepadType(pad)) {
    case SDL_GAMEPAD_TYPE_XBOX360: return "xbox360";
    case SDL_GAMEPAD_TYPE_PS3: return "ps3";
    case SDL_GAMEPAD_TYPE_PS4: return "ps4";
    case SDL_GAMEPAD_TYPE_PS5: return "ps5";
    case SDL_GAMEPAD_TYPE_GAMECUBE: return "gc";
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO: return "switch";
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT: return "switchleft";
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT: return "switchright";
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return "switchpair";
    default: return "xbox";
    }
}

std::string ActiveDevice()
{
    std::lock_guard lock(g.mutex);
    return g.active;
}

std::span<const ActionState> Frame(Scope scope, std::span<const HostInput> script)
{
    std::lock_guard lock(g.mutex);
    Start();
    if (InputBindings::InputBlocked()) Drop();
    for (Held& h : g.held) h.down = false;

    for (int k = 1; k < SDL_SCANCODE_COUNT; ++k) if (g.keys[k] || g.tappedKeys[k]) Note("", 0, Key(k), 1, scope);
    for (int b = 1; b <= 5; ++b) if (g.buttons[b] || g.tappedButtons[b]) Note("", 0, Mouse(b), 1, scope);
    g.tappedKeys.reset();
    g.tappedButtons.reset();

    if (g.wheelPulse > 0) --g.wheelPulse == 0 ? void(g.wheelPulse = -kWheelFrames) : void();
    else if (g.wheelPulse < 0) ++g.wheelPulse;
    if (g.wheelPulse == 0) {
        for (int d = 0; d < 4; ++d) {
            if (g.wheelQueue[d] == 0) continue;
            --g.wheelQueue[d];
            g.wheelDirection = d;
            g.wheelPulse = kWheelFrames;
            break;
        }
    }
    if (g.wheelPulse > 0) Note("", 0, Wheel(static_cast<Direction>(g.wheelDirection)), 1, scope);
    for (const HostInput input : script) {
        if (!input.Pad()) NoteUse("");
        Note(input.Pad() ? g.active : "", 0, input, 1, scope);
    }

    if (!InputBindings::InputBlocked()) {
        for (auto& [id, pad] : g.pads) {
            for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; ++b) {
                if (!pad.tapped[b] && !SDL_GetGamepadButton(pad.pad, static_cast<SDL_GamepadButton>(b))) continue;
                if (const HostInput input = FromButton(pad, b)) Note(pad.style, id, input, 1, scope);
            }
            pad.tapped = {};
            for (int a = 0; a < SDL_GAMEPAD_AXIS_COUNT; ++a) {
                const float v = std::clamp(SDL_GetGamepadAxis(pad.pad, static_cast<SDL_GamepadAxis>(a)) / 32767.0f, -1.0f, 1.0f);
                if (std::fabs(v) > kDeadZone) Note(pad.style, id, Axis(a, v < 0), std::fabs(v), scope);
            }
        }
    }

    g.actions.resize(Actions().size());
    std::vector<ActionState> now(g.actions.size());
    for (const Held& h : g.held) {
        if (!h.down) continue;
        for (const size_t a : h.actions) {
            now[a].value = std::max(now[a].value, h.value);
            now[a].pad |= h.input.Pad();
        }
    }
    std::erase_if(g.held, [](const Held& h) { return !h.down; });
    for (size_t a = 0; a < now.size(); ++a) {
        const bool before = g.actions[a].held;
        now[a].held = now[a].value >= (before ? kLetGo : kPress);
        now[a].pressed = now[a].held && !before;
        now[a].released = !now[a].held && before;
        if (now[a].released) now[a].pad = g.actions[a].pad;
    }
    g.actions = std::move(now);
    return g.actions;
}

MouseMotion TakeMouseMotion()
{
    std::lock_guard lock(g.mutex);
    return std::exchange(g.motion, {});
}

void AddMouseMotion(double dx, double dy)
{
    std::lock_guard lock(g.mutex);
    g.motion.dx += dx;
    g.motion.dy += dy;
}

uint32_t Generation() { return g_generation.load(); }

} // namespace InputMapping
