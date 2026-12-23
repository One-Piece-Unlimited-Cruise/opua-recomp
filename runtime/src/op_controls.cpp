// op_controls.cpp - actions of the One Piece Unlimited games (see op_controls.h). Shared by the three recompilations.
#include "op_controls.h"

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_scancode.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>

namespace {
using namespace InputMapping;

constexpr const char *kMoveGroup = "Movement and camera", *kFieldGroup = "Adventure and battle", *kMenuGroup = "Menus";
constexpr HostInput kNone{};
constexpr int LX = SDL_GAMEPAD_AXIS_LEFTX, LY = SDL_GAMEPAD_AXIS_LEFTY, RX = SDL_GAMEPAD_AXIS_RIGHTX, RY = SDL_GAMEPAD_AXIS_RIGHTY,
              LT = SDL_GAMEPAD_AXIS_LEFT_TRIGGER, RT = SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;

// In the order of OpControls::Act. The gamepad layout: face buttons fight (bottom jumps, left strikes, top swings the
// Wii Remote, right dodges), shoulders hold the two skills, triggers aim, the right stick turns the camera.
constexpr ActionInfo kActions[] = {
    {"Move up", "move_up", kMoveGroup, Scope::Always, {Key(SDL_SCANCODE_W)}, {Axis(LY, true)}},
    {"Move down", "move_down", kMoveGroup, Scope::Always, {Key(SDL_SCANCODE_S)}, {Axis(LY)}},
    {"Move left", "move_left", kMoveGroup, Scope::Always, {Key(SDL_SCANCODE_A)}, {Axis(LX, true)}},
    {"Move right", "move_right", kMoveGroup, Scope::Always, {Key(SDL_SCANCODE_D)}, {Axis(LX)}},
    {"Walk on / off", "walk", kMoveGroup, Scope::Always, {Key(SDL_SCANCODE_CAPSLOCK)}, {}},
    {"Camera up", "camera_up", kMoveGroup, Scope::Field, {}, {Axis(RY, true)}},
    {"Camera down", "camera_down", kMoveGroup, Scope::Field, {}, {Axis(RY)}},
    {"Camera left", "camera_left", kMoveGroup, Scope::Field, {}, {Axis(RX, true)}},
    {"Camera right", "camera_right", kMoveGroup, Scope::Field, {}, {Axis(RX)}},
    {"Jump", "jump", kFieldGroup, Scope::Always, {Key(SDL_SCANCODE_SPACE), Key(SDL_SCANCODE_K)}, {Button(SDL_GAMEPAD_BUTTON_SOUTH)}},
    {"Dodge (hold: dash)", "dodge", kFieldGroup, Scope::Always, {Key(SDL_SCANCODE_LSHIFT), Key(SDL_SCANCODE_RSHIFT)}, {Button(SDL_GAMEPAD_BUTTON_EAST)}},
    {"Attack", "attack", kFieldGroup, Scope::Always, {Mouse(SDL_BUTTON_LEFT), Key(SDL_SCANCODE_J)}, {Button(SDL_GAMEPAD_BUTTON_WEST)}},
    {"Shake attack / swing tool", "shake", kFieldGroup, Scope::Field, {Mouse(SDL_BUTTON_RIGHT), Key(SDL_SCANCODE_L)}, {Button(SDL_GAMEPAD_BUTTON_NORTH)}},
    {"Skill 1", "skill_1", kFieldGroup, Scope::Always, {Key(SDL_SCANCODE_Q)}, {Button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER)}},
    {"Skill 2", "skill_2", kFieldGroup, Scope::Always, {Key(SDL_SCANCODE_R)}, {Button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)}},
    {"Lock on / center camera", "lock_on", kFieldGroup, Scope::Always, {Mouse(SDL_BUTTON_MIDDLE), Key(SDL_SCANCODE_T)}, {Axis(LT)}},
    {"Next target", "next_target", kFieldGroup, Scope::Field, {Wheel(Up), Wheel(Down)}, {Axis(RT)}},
    {"Break free (shake the Nunchuk)", "break_free", kFieldGroup, Scope::Always, {Key(SDL_SCANCODE_O)}, {Button(SDL_GAMEPAD_BUTTON_RIGHT_STICK)}},
    {"Talk / check", "interact", kFieldGroup, Scope::Always, {Key(SDL_SCANCODE_E), Key(SDL_SCANCODE_RETURN)}, {}},
    {"Look around", "look", kFieldGroup, Scope::Always, {Key(SDL_SCANCODE_V)}, {Button(SDL_GAMEPAD_BUTTON_LEFT_STICK)}},
    {"Choose character", "character", kFieldGroup, Scope::Always, {Key(SDL_SCANCODE_C), Key(SDL_SCANCODE_X)}, {Button(SDL_GAMEPAD_BUTTON_BACK)}},
    {"Item 1", "item_1", kFieldGroup, Scope::Always, {Key(SDL_SCANCODE_1)}, {}},
    {"Item 2", "item_2", kFieldGroup, Scope::Always, {Key(SDL_SCANCODE_2)}, {}},
    {"Item 3", "item_3", kFieldGroup, Scope::Always, {Key(SDL_SCANCODE_3)}, {}},
    {"Next item page", "item_page", kFieldGroup, Scope::Always, {Key(SDL_SCANCODE_4)}, {}},
    {"Pause menu", "pause", kFieldGroup, Scope::Field, {Key(SDL_SCANCODE_ESCAPE)}, {Button(SDL_GAMEPAD_BUTTON_START)}},
    {"Confirm", "menu_confirm", kMenuGroup, Scope::Menu, {}, {Button(SDL_GAMEPAD_BUTTON_SOUTH)}},
    {"Back", "menu_back", kMenuGroup, Scope::Menu, {Mouse(SDL_BUTTON_RIGHT), Key(SDL_SCANCODE_ESCAPE)}, {Button(SDL_GAMEPAD_BUTTON_EAST)}},
    {"Change view / sort (C)", "menu_c", kMenuGroup, Scope::Menu, {}, {Button(SDL_GAMEPAD_BUTTON_NORTH)}},
    {"Discard (-)", "menu_minus", kMenuGroup, Scope::Menu, {Key(SDL_SCANCODE_X)}, {Button(SDL_GAMEPAD_BUTTON_WEST)}},
    {"Menu (+)", "menu_plus", kMenuGroup, Scope::Always, {Key(SDL_SCANCODE_TAB)}, {Button(SDL_GAMEPAD_BUTTON_START)}},
    {"Back (everywhere)", "back", kMenuGroup, Scope::Always, {Key(SDL_SCANCODE_BACKSPACE)}, {}},
    {"D-pad up / item 1", "dpad_up", kMenuGroup, Scope::Always, {Key(SDL_SCANCODE_UP)}, {Button(SDL_GAMEPAD_BUTTON_DPAD_UP)}},
    {"D-pad down / item 3", "dpad_down", kMenuGroup, Scope::Always, {Key(SDL_SCANCODE_DOWN)}, {Button(SDL_GAMEPAD_BUTTON_DPAD_DOWN)}},
    {"D-pad left / item 2", "dpad_left", kMenuGroup, Scope::Always, {Key(SDL_SCANCODE_LEFT)}, {Button(SDL_GAMEPAD_BUTTON_DPAD_LEFT)}},
    {"D-pad right / item page", "dpad_right", kMenuGroup, Scope::Always, {Key(SDL_SCANCODE_RIGHT)}, {Button(SDL_GAMEPAD_BUTTON_DPAD_RIGHT)}},
    {"HOME Menu", "home", kMenuGroup, Scope::Always, {}, {Button(SDL_GAMEPAD_BUTTON_GUIDE)}},
};
static_assert(std::size(kActions) == OpControls::kActCount);
} // namespace

namespace InputMapping {

std::span<const ActionInfo> Actions() { return kActions; }

void AdjustPadDefaults(std::string_view style, std::vector<Slots>& bindings)
{
    using namespace OpControls;
    const auto set = [&](Act act, HostInput first, HostInput second = {}) { bindings[act] = {first, second}; };
    if (style.starts_with("switch")) {
        // Nintendo's own menus confirm with A on the right and go back with B at the bottom.
        set(MenuConfirm, Button(SDL_GAMEPAD_BUTTON_EAST));
        set(MenuBack, Button(SDL_GAMEPAD_BUTTON_SOUTH));
    }
    if (style == "gc") {
        // One shoulder button (Z), no Back, no stick clicks: A jumps, B strikes, X dodges, Y swings the Remote.
        set(MenuConfirm, Button(SDL_GAMEPAD_BUTTON_SOUTH));
        set(MenuBack, Button(SDL_GAMEPAD_BUTTON_WEST));
        set(MenuMinus, Button(SDL_GAMEPAD_BUTTON_EAST));
        set(Skill1, Axis(RT));
        set(Skill2, {});
        set(CharSelect, Button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER));
        for (const Act act : {TargetNext, Struggle, Look, Home}) set(act, {});
    }
    if (style == "switchleft" || style == "switchright") {
        // One Joy-Con held sideways: a stick, four buttons, SL and SR on top, its own shoulder buttons underneath.
        const bool left = style == "switchleft";
        set(MenuConfirm, Button(SDL_GAMEPAD_BUTTON_SOUTH));
        set(MenuBack, Button(SDL_GAMEPAD_BUTTON_EAST));
        set(LockOn, Button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER));
        set(Skill1, Button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER));
        set(Skill2, Button(left ? SDL_GAMEPAD_BUTTON_LEFT_PADDLE1 : SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1));
        set(Struggle, Button(left ? SDL_GAMEPAD_BUTTON_LEFT_PADDLE2 : SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2));
        set(CharSelect, Button(SDL_GAMEPAD_BUTTON_LEFT_STICK));
        for (const Act act : {CameraUp, CameraDown, CameraLeft, CameraRight, TargetNext, Look, DpadUp, DpadDown, DpadLeft, DpadRight}) set(act, {});
    }
}

} // namespace InputMapping

namespace OpControls {
namespace {

constexpr uint32_t kLeft = 0x0001, kRight = 0x0002, kDown = 0x0004, kUp = 0x0008, kPlus = 0x0010, k1 = 0x0200, kB = 0x0400, kA = 0x0800,
                   kMinus = 0x1000, kZ = 0x2000, kC = 0x4000, kHome = 0x8000;
constexpr int kDodgeTapFrames = 12;        // <= 200 ms is a tap (dodge on release); longer starts the dash
constexpr double kCameraStickPx = 14.0;    // the camera stick pushed all the way = this many mouse pixels a frame

// A few buttons on one frame. Dodge is A + B on the same frame (EvadeCanEnter), the dash a double tap of C within 12
// frames and C held (DashCanEnter), the skills C then C + A or C + a shake, the next target a double tap of Z.
struct Macro { uint32_t hold = 0; bool shake = false; };
struct {
    std::deque<Macro> queue;
    bool walk = false;
    bool dodging = false, dashing = false;
    int dodgeFrames = 0, dashFrames = 0;
    std::vector<ActionState> actions = std::vector<ActionState>(kActCount);
} s;

} // namespace

bool Held(Act act) { return s.actions[act].held; }
bool Pressed(Act act) { return s.actions[act].pressed; }

Sample Read(bool ui, std::span<const HostInput> script)
{
    const auto states = Frame(ui ? Scope::Menu : Scope::Field, script);
    s.actions.assign(states.begin(), states.end());
    const auto held = [](Act a) { return s.actions[a].held; };
    const auto pressed = [](Act a) { return s.actions[a].pressed; };
    const auto queue = [](std::initializer_list<Macro> macros) { s.queue.insert(s.queue.end(), macros); };

    if (pressed(WalkToggle)) s.walk = !s.walk;
    // In menus a gamepad's shoulder button must not confirm by accident; the keyboard keeps what Q and R always did there.
    const auto skill = [&](Act a) { return pressed(a) && !(ui && s.actions[a].pad); };
    if (skill(Skill1)) queue({{kC}, {kC | kA}, {kC | kA}, {kC}});
    if (skill(Skill2)) queue({{kC}, {kC, true}, {kC}, {kC}});
    if (pressed(Pause) || pressed(MenuPlus)) queue({{kPlus}, {kPlus}});
    if (pressed(TargetNext)) queue({{kZ}, {}, {kZ}, {}});
    if (pressed(Dodge)) { s.dodging = true; s.dashing = false; s.dodgeFrames = 0; }
    if (s.dodging && !held(Dodge)) {
        if (!s.dashing && !ui) { s.queue.push_front({kA | kB}); s.queue.push_front({kA | kB}); }
        s.dodging = false;
    }
    bool dash = false;
    if (s.dodging) {
        ++s.dodgeFrames;
        if (!s.dashing && s.dodgeFrames > kDodgeTapFrames && !ui) {
            s.dashing = true;
            queue({{kC}, {}, {kC}});
            s.dashFrames = 3;
        }
        if (s.dashing) { if (s.dashFrames > 0) --s.dashFrames; else dash = true; }
    }
    Macro macro;
    if (!s.queue.empty()) { macro = s.queue.front(); s.queue.pop_front(); }

    Sample r;
    r.hold = macro.hold;
    if (held(Attack) || held(Interact) || held(MenuConfirm)) r.hold |= kA;
    if (held(Jump) || held(Back) || held(MenuBack)) r.hold |= kB;
    if (dash || held(MenuC) || (ui && held(Dodge))) r.hold |= kC;  // in menus the dodge key is C (Arrange, Zoom Map)
    if (held(LockOn)) r.hold |= kZ;
    if (held(Look)) r.hold |= k1;
    if (held(CharSelect) || held(MenuMinus)) r.hold |= kMinus;
    if (held(Home)) r.hold |= kHome;
    // In menus and windows the movement inputs also send the D-pad.
    if (held(DpadUp) || held(Item1) || (ui && held(MoveUp))) r.hold |= kUp;
    if (held(DpadLeft) || held(Item2) || (ui && held(MoveLeft))) r.hold |= kLeft;
    if (held(DpadDown) || held(Item3) || (ui && held(MoveDown))) r.hold |= kDown;
    if (held(DpadRight) || held(ItemPage) || (ui && held(MoveRight))) r.hold |= kRight;

    r.sx = s.actions[MoveRight].value - s.actions[MoveLeft].value;
    r.sy = s.actions[MoveUp].value - s.actions[MoveDown].value;
    if (const float length = std::hypot(r.sx, r.sy); length > 1.0f) { r.sx /= length; r.sy /= length; }
    if (s.walk) { r.sx *= 0.5f; r.sy *= 0.5f; }  // inside the 0.2-0.82 band (walk, lock-on strafe)

    r.shake = r.toolKey = held(Shake) && !ui;
    r.padShake = r.shake && s.actions[Shake].pad;
    r.shakePulse = macro.shake;
    r.nunchukShake = held(Struggle);
    r.cast = held(Attack);
    r.hookEdge = pressed(Shake);
    r.quitEdge = pressed(Jump) || pressed(Back);

    const MouseMotion mouse = TakeMouseMotion();
    // Squared, so that small tilts aim and large ones turn.
    const auto stick = [](Act plus, Act minus) { const double v = s.actions[plus].value - s.actions[minus].value; return v * std::fabs(v) * kCameraStickPx; };
    const double cx = stick(CameraRight, CameraLeft), cy = stick(CameraDown, CameraUp);
    r.stickCamera = cx != 0 || cy != 0;
    r.lookX = mouse.dx + cx;
    r.lookY = mouse.dy + cy;
    return r;
}

std::vector<PromptInput> Prompt(std::string_view name, std::string_view device)
{
    // The first action of a list with an input bound to it: on a gamepad "talk" is the attack button.
    struct Named { std::string_view name; std::initializer_list<Act> actions; };
    static const Named kNamed[] = {
        {"attack", {Attack}}, {"jump", {Jump}}, {"dodge", {Dodge}}, {"shake", {Shake}}, {"skill1", {Skill1}}, {"skill2", {Skill2}},
        {"lockOn", {LockOn}}, {"look", {Look}}, {"charSelect", {CharSelect}}, {"pause", {Pause, MenuPlus}},
        {"interact", {Interact, Attack}}, {"A", {MenuConfirm, Interact, Attack}}, {"B", {MenuBack, Back, Jump}}, {"C", {MenuC, Dodge}},
        {"Z", {LockOn}}, {"minus", {MenuMinus, CharSelect}}, {"menu", {MenuPlus, Pause}}, {"fishCast", {Attack}}, {"fishHook", {Shake}},
        {"fishQuit", {Jump, Back}}, {"fishLeanLeft", {MoveLeft}}, {"fishLeanRight", {MoveRight}}, {"fishRaise", {MoveUp}},
    };
    const auto first = [&](Act act) {
        for (const HostInput input : Get(device, act)) if (input) return input;
        return HostInput{};
    };
    const auto group = [&](std::initializer_list<Act> acts, bool whole) {
        std::vector<PromptInput> inputs;
        for (const Act act : acts) inputs.push_back({first(act)});
        // All directions on one stick, or on the D-pad: one picture.
        const HostInput a = inputs.front().input;
        const auto stick = [](HostInput i) { return i.kind != HostInput::Kind::PadAxis ? 0 : i.code == LX || i.code == LY ? 1 : i.code == RX || i.code == RY ? 2 : 0; };
        if (whole && stick(a) != 0 && std::all_of(inputs.begin(), inputs.end(), [&](const PromptInput& p) { return stick(p.input) == stick(a); }))
            return std::vector<PromptInput>{{a, true}};
        return inputs;
    };
    if (name == "move") return group({MoveUp, MoveLeft, MoveDown, MoveRight}, true);
    if (name == "dpad") return group({DpadUp, DpadLeft, DpadDown, DpadRight}, false);
    if (name == "dpadLR") return group({DpadLeft, DpadRight}, false);
    for (const Named& n : kNamed) {
        if (n.name != name) continue;
        for (const Act act : n.actions) if (const HostInput input = first(act)) return {{input}};
        return {{HostInput{}}};
    }
    return {};
}

} // namespace OpControls
