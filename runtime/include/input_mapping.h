#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

union SDL_Event;
struct SDL_Gamepad;

// Bindings of the keyboard, the mouse and every gamepad to the game's actions. The game's own table of actions
// (hle/<game>/controls.cpp) says what can be bound, what it is bound to at first, and turns the actions into Wii Remote
// buttons. An action takes up to two inputs on the keyboard and mouse and two on a gamepad. Set on the F10 Controls page
// and saved in Config.toml by readable names:
//
//   [keyboard]
//   jump = ["Space", "K"]
//   [gamepad_xbox]            # one table per kind of gamepad (IconStyle)
//   jump = ["a"]
//
// An action belongs to a scope. The same input can do one thing on the field and another in menus: where both an "always"
// action and one of the current scope hold it, the one of the current scope wins. Which action an input stands for is
// decided when it goes down and kept until it is released, so a button held across a scene change does not turn into
// another one.
namespace InputMapping {

struct HostInput {
    enum class Kind : uint8_t { None, Key, MouseButton, Wheel, PadButton, PadAxis };
    Kind kind = Kind::None;
    int code = 0;           // SDL scancode; SDL mouse button (1-5); Direction; SDL_GamepadButton; SDL_GamepadAxis
    bool negative = false;  // PadAxis: the direction towards the minimum (left, up)
    bool operator==(const HostInput&) const = default;
    explicit operator bool() const { return kind != Kind::None; }
    bool Pad() const { return kind == Kind::PadButton || kind == Kind::PadAxis; }
};
enum Direction { Up, Down, Left, Right };

constexpr HostInput Key(int scancode) { return {HostInput::Kind::Key, scancode}; }
constexpr HostInput Mouse(int button) { return {HostInput::Kind::MouseButton, button}; }
constexpr HostInput Wheel(Direction d) { return {HostInput::Kind::Wheel, d}; }
constexpr HostInput Button(int button) { return {HostInput::Kind::PadButton, button}; }
constexpr HostInput Axis(int axis, bool negative = false) { return {HostInput::Kind::PadAxis, axis, negative}; }

enum class Scope : uint8_t { Always, Field, Menu };
constexpr size_t kSlots = 2;
using Slots = std::array<HostInput, kSlots>;

struct ActionInfo {
    const char* name;   // on the Controls page
    const char* key;    // in Config.toml
    const char* group;  // heading on the Controls page
    Scope scope;
    Slots keyboard;     // defaults
    Slots pad;          // defaults of a full gamepad (two sticks, four shoulders)
};

// ---- supplied by the game (hle/<game>/controls.cpp) ----
std::span<const ActionInfo> Actions();
// Changes the default pad layout for a kind of gamepad that lacks inputs or labels them otherwise.
void AdjustPadDefaults(std::string_view style, std::vector<Slots>& bindings);

// ---- bindings ----
// The device a set of bindings belongs to: "" = keyboard and mouse, else a gamepad's IconStyle.
Slots Get(std::string_view device, size_t action);
// Takes the input from every action that could not use it any more: one of the same scope, and an "always" action that the new one
// would hide (or that would be hidden by one there already), except where the first layout has the two share an input.
void Set(std::string_view device, size_t action, size_t slot, HostInput input);
void RestoreDefaults(std::string_view device);
std::vector<Slots> Defaults(std::string_view device);

std::string InputName(HostInput input);         // "Mouse Left", "W", "Wheel Up", "a", "lefttrigger", "leftx-"; "" for None
HostInput ParseInput(std::string_view name, bool pad);
// The input an event stands for when it starts: a key or button going down, the wheel turning, a stick or trigger past
// half way. Fingers resting on the touch sensors of the newer Steam Controllers do not count.
HostInput FromEvent(const SDL_Event& event);

// ---- devices ----
struct Pad {
    uint32_t id;        // SDL_JoystickID
    std::string name;
    std::string style;
};
std::vector<Pad> Pads();
// The picture and layout family of a gamepad: "xbox360", "xbox", "ps3", "ps4", "ps5", "gc", "switch" (Pro Controller),
// "switch2" (Switch 2 Pro, a pair of Joy-Con 2), "switchpair", "switchleft", "switchright" (one Joy-Con held sideways),
// "steam1" (2015), "steam2" (the second Steam Controller, the Steam Deck). Unknown pads: "xbox".
std::string IconStyle(SDL_Gamepad* pad);
// The device used last ("" = keyboard and mouse). Before anything was used: a connected gamepad.
std::string ActiveDevice();

// ---- once per game frame ----
struct ActionState {
    float value = 0;        // 0..1, analog for sticks and triggers
    bool held = false;
    bool pressed = false;   // went down since the last frame
    bool released = false;
    bool pad = false;       // held by a gamepad
};
struct MouseMotion { double dx = 0, dy = 0; };
// Reads all actions for the scope the game is in now. `script`: inputs a test script holds.
std::span<const ActionState> Frame(Scope scope, std::span<const HostInput> script = {});
MouseMotion TakeMouseMotion();       // pixels since the last call
void AddMouseMotion(double dx, double dy);

// Grows with every change of what a prompt could show: a binding, the active device, the keyboard layout.
uint32_t Generation();

} // namespace InputMapping
