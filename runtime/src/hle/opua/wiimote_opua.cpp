// OPUA virtual Wii Remote + Nunchuk at the KPAD layer, and the mouse camera.
//
// One Piece Unlimited Adventure (RIPEAF) reads the remote only through its Wii pad class (ALPad.cpp / ALPadImp.h;
// called ALPadWii here after the UC2 engine, the class name is not in the DOL):
//   ALPadWii::Read 80283228 /*uc2:803f7520*/ calls KPADRead(chan = pad +0x5758, pad + slot * 0x840 + 0xFC, 16)
//     (801c9e58 /*uc2:8031225c*/), stores the count at pad +0x42FC + slot * 4, keeps the older samples of the
//     16-sample ring (memmove of (16 - n) * 0x84), then WPADProbe(chan, pad +0x4320) (802cb554 /*uc2:802d0e00*/)
//     decides pad +0x431C (connected) and the device type, and ALPadWii::ConvertKpadToRaw 80282ba8
//     /*uc2:803f6e58*/ turns the newest sample into the game's own bits.
//   KPADStatus in this KPAD build ("release build: May 17 2007", older than UC2's) is 0x84 bytes (UC2: 0xB0):
//     KPADRead copies 0x84-byte records out of the KPAD work (803e3a30 + chan * 0x524) and ALPadWii's ring stride
//     0x840 = 16 * 0x84. ConvertKpadToRaw reads hold +0x00, dev_type +0x5C (== 1 with probe type 1: the Nunchuk
//     stick), the stick +0x60 / +0x64 (y negated), the Nunchuk acceleration +0x68..+0x70 (into pad +0x4F58) and the
//     remote acceleration +0x0C..+0x14 and pointer +0x20 / +0x24 (into pad +0x4758 / +0x4358) of every sample.
//   WiiMotion::Update 8004b754 runs WiiMotion::AnalyzeSample 8004b350 once per sample of the last KPADRead, reading
//     acc_value +0x18 (80282770) and acc_speed +0x1C (80282790) straight from the ring; a sample with acc_value
//     above 1.1 (r2-0x7784) counts as motion, the gesture it publishes lands in WiiMotion +0x1320.
// Upstream (MKWii) only passes real remotes through an emulated Bluetooth controller, so the game gets a virtual
// remote here: channel 0 is a remote with a Nunchuk attached, channels 1-3 are empty. The game's WPAD/Bluetooth
// stack still runs translated underneath and simply sees no hardware. KPADRead and WPADProbe are always replaced
// (a recompiled PC build has no Bluetooth remote to read); the mouse camera follows [game] mouse_camera.
//
// Sources, OR-ed together every read:
//   keyboard + mouse  the Play app's control scheme (programs/apps/shared/web/input/controller.js, its default
//             bindings, hardcoded; see kBindings below). Every action ends in Wii buttons / stick / acceleration:
//               WASD stick (CapsLock toggles walk = half tilt), Space/K jump = B, LMB/J attack = A,
//               RMB/L shake = a held Remote swing, Shift tap = A + B on one frame (on release within 12 frames),
//               Shift held = C, -, C, then C held, Q skill 1 = C then C + A, R skill 2 = C then C + shake,
//               MMB/T = Z, wheel = Z double-tap, O = Nunchuk shake, E/Enter = A, V = 1, C = -, X = -,
//               1/2/3/4 = D-pad up/left/down/right, arrows = D-pad, Esc = + (pause), Tab = +, Backspace = B.
//             The macros (Shift dodge / dash, Q / R skills, wheel target switch) are the Unlimited Cruise moves the
//             Play app was written for. In OPUA the Shift tap (A + B) starts the dodge (action 13, check 800207b8:
//             A and B triggered together) and the Shift hold (a C double-tap, then C held) the dash (action 5,
//             CharaObj::CheckDashStart 80020088), also while locked on (seen 2026-12-10); the Q / R skills are
//             not checked.
//             In menus and windows ("ui": no field camera runs, follow / first-person / lock-on, see FieldCamera
//             below) Esc and RMB mean
//             B, WASD also send the D-pad and Shift is C, as in the Play app. In the camp menu's top list, where B
//             only moves the cursor to Back, a right click also fires Back (OpuaInput_CampMenuPad below).
//             Mouse look: on the field the mouse is captured (relative mode) and turns the follow / first-person
//             camera ([game] mouse_camera; see "Mouse camera" below); menus free it, Alt held frees it.
//             Fishing: while the rod is out fishing_pc.cpp owns A, B, D-pad Right and the accelerometer (the Play app's
//             Simple-input fishing keys: LMB cast / reel, RMB hook, A / D lean, W raise, Space reel in / rod away).
//             Tools: with a pickaxe / net in the hand, RMB / L held turns a mouse drag into one swing per stroke
//             (down = overhead, sideways = the side swings; a click = overhead) and the camera holds still while the
//             key is held ("Held tools" below; ported from the UC1 / UC2 recompilations). Not ported: the Play app's
//             viewer-only keys.
//             Input is ignored while the runtime overlay blocks input.
//   gamepad   first SDL gamepad: South=A East=B West=1 North=2 Start=+ Back=- Guide=HOME, D-pad, left stick,
//             left trigger=Z left shoulder=C, right shoulder=shake
//   script    OPUA_INPUT_SCRIPT="<sec>:<buttons>[:<dur>],..." with buttons joined by '+', e.g. "8:A:0.2,12:A+B"
//             (SHOT=<name> asks tools/run.ps1 -ShotOnRequest for build/logs/run_<name>.png)
//             (seconds since the first KPADRead; default duration 0.15 s). Stick: SX=-1..1 / SY=-1..1 tokens.
//             "S<hex mode>@<sec>:<buttons>[:<dur>]" counts from the first read that sees the BattleCamera in that
//             mode (+0x44; 0 = the follow camera), e.g. "S0@3:A" presses A 3 s after the field camera first runs.
//             It fires only while the camera is still in that mode. Key tokens "KEY_<SDL scancode name>" /
//             "MOUSE_LEFT|MIDDLE|RIGHT" / "WHEEL" press keyboard / mouse inputs through the scheme above (for tests),
//             e.g. "S0@4:KEY_LSHIFT:0.1"; "MDX=<px>" / "MDY=<px>" move the mouse that many pixels a frame while the
//             event lasts.
//   OPUA_TRACE_INPUT=1 logs every change of the written hold word, the ui flag, shake pulses and mouse camera steps.
#include "hle_stubs.h"
#include "fishing_motion.h"
#include "fishing_pc.h"
#include "dev_pages.h"
#include "game_text.h"
#include "guest_call.h"
#include "abi_bridge.h"
#include "guest_function_imports.h"
#include "input_bindings.h"
#include "memory.h"
#include "runtime_config.h"
#include "runtime_log.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_scancode.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace {

// KPAD hold bits (RVL SDK WPAD_BUTTON_*; ConvertKpadToRaw 80282ba8 maps each one to a game bit).
constexpr uint32_t kLeft = 0x0001, kRight = 0x0002, kDown = 0x0004, kUp = 0x0008, kPlus = 0x0010;
constexpr uint32_t k2 = 0x0100, k1 = 0x0200, kB = 0x0400, kA = 0x0800, kMinus = 0x1000, kZ = 0x2000, kC = 0x4000,
                   kHome = 0x8000;
// KPADStatus size: KPADRead 801c9e58 copies 0x84-byte records; ALPadWii's ring is 16 * 0x84 = 0x840 a slot.
constexpr uint32_t kKpadStatusSize = 0x84;  /*uc2:0xB0*/
constexpr double kPi = 3.14159265358979323846;

bool GuestPtr(uint32_t p) { return (p >= 0x80000000u && p < 0x81800000u) || (p >= 0x90000000u && p < 0x94000000u); }

// ---------------------------------------------------------------------------------------------------------------
// Keyboard + mouse: the Play app's VirtualController (controller.js), default bindings only.
// ---------------------------------------------------------------------------------------------------------------
enum Act : uint8_t {
    MoveUp, MoveDown, MoveLeft, MoveRight, WalkToggle, Jump, Dodge, Attack, Shake, Skill1, Skill2, LockOn, TargetNext,
    Struggle, Interact, Look, CharSelect, Item1, Item2, Item3, ItemPage, DpadUp, DpadDown, DpadLeft, DpadRight, Pause,
    Menu, Back, MinusBtn, kActCount
};

// Input codes: SDL scancodes, then the mouse buttons and the wheel after SDL_SCANCODE_COUNT.
constexpr int kMouseLeft = SDL_SCANCODE_COUNT, kMouseMiddle = SDL_SCANCODE_COUNT + 1,
              kMouseRight = SDL_SCANCODE_COUNT + 2, kWheel = SDL_SCANCODE_COUNT + 3, kCodeCount = SDL_SCANCODE_COUNT + 4;

struct Binding { Act act; int code; };
// controller.js ACTIONS defaults (KeyboardEvent.code -> SDL scancode; Mouse0/1/2 = left/middle/right).
constexpr Binding kBindings[] = {
    {MoveUp, SDL_SCANCODE_W}, {MoveDown, SDL_SCANCODE_S}, {MoveLeft, SDL_SCANCODE_A}, {MoveRight, SDL_SCANCODE_D},
    {WalkToggle, SDL_SCANCODE_CAPSLOCK},
    {Jump, SDL_SCANCODE_SPACE}, {Jump, SDL_SCANCODE_K},
    {Dodge, SDL_SCANCODE_LSHIFT}, {Dodge, SDL_SCANCODE_RSHIFT},
    {Attack, kMouseLeft}, {Attack, SDL_SCANCODE_J},
    {Shake, kMouseRight}, {Shake, SDL_SCANCODE_L},
    {Skill1, SDL_SCANCODE_Q}, {Skill2, SDL_SCANCODE_R},
    {LockOn, kMouseMiddle}, {LockOn, SDL_SCANCODE_T},
    {TargetNext, kWheel},
    {Struggle, SDL_SCANCODE_O},
    {Interact, SDL_SCANCODE_E}, {Interact, SDL_SCANCODE_RETURN},
    {Look, SDL_SCANCODE_V},
    {CharSelect, SDL_SCANCODE_C},
    {Item1, SDL_SCANCODE_1}, {Item2, SDL_SCANCODE_2}, {Item3, SDL_SCANCODE_3}, {ItemPage, SDL_SCANCODE_4},
    {DpadUp, SDL_SCANCODE_UP}, {DpadDown, SDL_SCANCODE_DOWN}, {DpadLeft, SDL_SCANCODE_LEFT},
    {DpadRight, SDL_SCANCODE_RIGHT},
    {Pause, SDL_SCANCODE_ESCAPE}, {Menu, SDL_SCANCODE_TAB}, {Back, SDL_SCANCODE_BACKSPACE},
    {MinusBtn, SDL_SCANCODE_X},
};
constexpr int kDodgeTapFrames = 12;   // <= 200 ms counts as a tap (A + B on release); longer starts the C sequence

struct Macro { bool A = false, B = false, C = false, Z = false, PLUS = false, shake = false; };
// Macro from a button list, e.g. Mac("CA") = C + A; letters A B C Z P (= +) S (= Remote shake).
Macro Mac(const char* bits) {
    Macro m;
    for (const char* p = bits; *p; ++p) {
        switch (*p) {
        case 'A': m.A = true; break; case 'B': m.B = true; break; case 'C': m.C = true; break;
        case 'Z': m.Z = true; break; case 'P': m.PLUS = true; break; case 'S': m.shake = true; break;
        default: break;
        }
    }
    return m;
}

struct Keyboard {
    std::mutex m;
    std::array<bool, kCodeCount> held{};
    std::array<bool, kCodeCount> latched{};   // pressed since the last sample: a tap shorter than a frame counts once
    std::array<std::vector<Act>, kCodeCount> acts{};
    std::deque<Macro> queue;
    int wheel = 0;
    double mouseDx = 0, mouseDy = 0;   // mouse movement since the last sample, pixels
    bool walk = false;
    struct { bool on = false; int frames = 0; bool dash = false; int hold = 0; } dodge;
    uint64_t frame = 0;
    std::atomic<bool> ui{true};
    std::atomic<bool> captured{false};   // relative mouse mode is on (OpuaInput_UpdateMouseCapture)
    bool watching = false;
} kb;

bool ActHeldLocked(Act a) {
    for (const Binding& b : kBindings)
        if (b.act == a && (kb.held[b.code] || kb.latched[b.code])) return true;
    return false;
}

void PressLocked(int code) {
    if (code < 0 || code >= kCodeCount || kb.held[code]) return;
    kb.held[code] = true;
    kb.latched[code] = true;
    const bool ui = kb.ui.load(std::memory_order_relaxed);
    for (Act a : kb.acts[code]) {
        switch (a) {
        case WalkToggle: kb.walk = !kb.walk; break;
        case Skill1: kb.queue.insert(kb.queue.end(), {Mac("C"), Mac("CA"), Mac("CA"), Mac("C")}); break;
        case Skill2: kb.queue.insert(kb.queue.end(), {Mac("C"), Mac("CS"), Mac("C"), Mac("C")}); break;
        case Pause: kb.queue.insert(kb.queue.end(), 2, ui ? Mac("B") : Mac("P")); break;
        case Menu: kb.queue.insert(kb.queue.end(), 2, Mac("P")); break;
        case Dodge: kb.dodge.on = true; kb.dodge.frames = 0; kb.dodge.dash = false; break;
        default: break;
        }
    }
}

void ReleaseLocked(int code) {
    if (code < 0 || code >= kCodeCount || !kb.held[code]) return;
    kb.held[code] = false;
    bool dodgeKey = false;
    for (Act a : kb.acts[code]) dodgeKey |= a == Dodge;
    if (dodgeKey && kb.dodge.on) {
        bool stillHeld = false;
        for (const Binding& b : kBindings) stillHeld |= b.act == Dodge && kb.held[b.code];
        if (!stillHeld) {
            // Tap: A + B on the same frame (the Play app's evade). Hold: the sequence ends with C.
            if (!kb.dodge.dash && !kb.ui.load(std::memory_order_relaxed)) {
                kb.queue.push_front(Mac("AB"));
                kb.queue.push_front(Mac("AB"));
            }
            kb.dodge.on = false;
        }
    }
}

void ClearLocked() {
    kb.held.fill(false);
    kb.latched.fill(false);
    kb.dodge.on = false;
}

int MouseCode(uint8_t button) {
    return button == SDL_BUTTON_LEFT ? kMouseLeft : button == SDL_BUTTON_MIDDLE ? kMouseMiddle
         : button == SDL_BUTTON_RIGHT ? kMouseRight : -1;
}

// Runs on the thread that pumps SDL events (aurora's SDL_PollEvent). Key repeats are ignored, as in the Play app.
bool SDLCALL EventWatch(void*, SDL_Event* e) {
    if (InputBindings::InputBlocked()) {
        // The runtime overlay owns input; drop what is held so nothing sticks when it closes.
        std::lock_guard<std::mutex> l(kb.m);
        ClearLocked();
        return true;
    }
    std::lock_guard<std::mutex> l(kb.m);
    switch (e->type) {
    case SDL_EVENT_KEY_DOWN: if (!e->key.repeat) PressLocked(e->key.scancode); break;
    case SDL_EVENT_KEY_UP: ReleaseLocked(e->key.scancode); break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN: PressLocked(MouseCode(e->button.button)); break;
    case SDL_EVENT_MOUSE_BUTTON_UP: ReleaseLocked(MouseCode(e->button.button)); break;
    case SDL_EVENT_MOUSE_WHEEL: if (e->wheel.y != 0) kb.wheel++; break;
    case SDL_EVENT_MOUSE_MOTION: kb.mouseDx += e->motion.xrel; kb.mouseDy += e->motion.yrel; break;
    case SDL_EVENT_WINDOW_FOCUS_LOST: ClearLocked(); break;
    default: break;
    }
    return true;
}

void InitKeyboard() {
    for (const Binding& b : kBindings) kb.acts[b.code].push_back(b.act);
    kb.watching = SDL_AddEventWatch(EventWatch, nullptr);
    if (!kb.watching)
        RT_LOG(RT_TAG_HLE) << "[opua] keyboard/mouse scheme: SDL_AddEventWatch failed: " << SDL_GetError() << std::endl;
}

// ---------------------------------------------------------------------------------------------------------------
// The field camera (battle_camera.cpp). OPUA has one camera object, the BattleCamera, at *(0x80449FA8) (r13-0x6A98;
// BattleCamera::GetInstance 80008680, built by 80008688). BattleCamera::SetMode 80009158 stores the mode at +0x44 and
// its update as a member pointer at +0x38..+0x40 (table 80360394); BattleCamera::Update 80008c08 calls it (80008cac)
// and afterwards clears flags +0x10 & ~0x13600 (80008cc0). Mode 0 = the follow camera 8000a83c (camera.ini [solo]),
// mode 1 = the first-person camera 8000bedc ([subject]); fishing switches to mode 4 (800519d4 at step 0).
// ^[inferred: a running mode 0 / 1 update means the player has the field; menus that stop the camera task count as
// "ui". Whether the update keeps running under the pause menu and talk windows is not traced.]
// ---------------------------------------------------------------------------------------------------------------
const uint32_t kBattleCameraPtr = MKW_GADDR(80449FA8);   /*uc2:80697950 (BattleCamera, +0x14 GWCameraManager)*/
const uint32_t kCameraParamPtr = MKW_GADDR(80449FB4);    // r13-0x6A8C: the chara/camera.ini parameter block
const uint32_t kSoloUpdate = MKW_GADDR(8000A83C);        /*uc2:804CAE14 GWCameraSolo::UpdateRotation*/
const uint32_t kSubjectUpdate = MKW_GADDR(8000BEDC);     /*uc2:804CC718 GWCameraSubject::Update*/
std::atomic<uint64_t> g_fieldCamFrame{0};          // kb.frame + 1 of the last mode 0 / 1 / 7 / 8 update (0 = never)
std::atomic<uint64_t> g_backClickFrame{0};         // kb.frame of the sample that saw a right-click press in a menu

bool FieldCamera() {
    const uint64_t f = g_fieldCamFrame.load(std::memory_order_relaxed);
    return f != 0 && kb.frame + 1 - f <= 3;
}

// BattleCamera mode (+0x44) for the script gate; 0xFFFFFFFF without a camera.
uint32_t CameraMode() {
    try {
        const uint32_t cam = Memory::Read32(kBattleCameraPtr);
        return GuestPtr(cam) ? Memory::Read32(cam + 0x44u) : 0xFFFFFFFFu;
    } catch (...) {
        return 0xFFFFFFFFu;
    }
}

struct KbSample {
    uint32_t hold = 0;
    float sx = 0, sy = 0;
    bool shake = false, shakePulse = false, nunchukShake = false;
    bool toolKey = false;           // the shake key (RMB / L) held in the field: a held tool's drag swing
    double mousePxX = 0, mousePxY = 0;  // mouse movement this frame, pixels
};
constexpr double kLookRadPerPx = 0.0025;   // controller.js LOOK_RAD_PER_PX

// controller.js read(): one sample per 60 Hz game frame.
KbSample ReadKeyboard(bool ui, const std::array<bool, kCodeCount>& scriptKeys, int scriptWheel) {
    std::lock_guard<std::mutex> l(kb.m);
    kb.ui.store(ui, std::memory_order_relaxed);
    // Script key presses behave like real key events (edges included).
    static std::array<bool, kCodeCount> lastScript{};
    for (int c = 0; c < kCodeCount; ++c) {
        if (scriptKeys[c] && !lastScript[c]) PressLocked(c);
        if (!scriptKeys[c] && lastScript[c]) ReleaseLocked(c);
    }
    lastScript = scriptKeys;
    kb.wheel += scriptWheel;
    auto h = [](Act a) { return ActHeldLocked(a); };

    // Held past the tap window -> C, release, C held (the Play app's dash: a C double-tap).
    bool dashC = false;
    if (kb.dodge.on) {
        kb.dodge.frames++;
        if (!kb.dodge.dash && kb.dodge.frames > kDodgeTapFrames && !ui) {
            kb.dodge.dash = true;
            kb.queue.insert(kb.queue.end(), {Mac("C"), Macro{}, Mac("C")});
            kb.dodge.hold = 3;
        }
        if (kb.dodge.dash) { if (kb.dodge.hold > 0) kb.dodge.hold--; else dashC = true; }
    }
    // Wheel: a Z double-tap (the Play app's switch target), sent whenever the field has control.
    if (kb.wheel > 0) {
        if (!ui) kb.queue.insert(kb.queue.end(), {Mac("Z"), Macro{}, Mac("Z"), Macro{}});
        kb.wheel = 0;
    }
    Macro m;
    if (!kb.queue.empty()) { m = kb.queue.front(); kb.queue.pop_front(); }

    const bool rmb = kb.held[kMouseRight] || kb.latched[kMouseRight];
    // A right-click press (latched only on a new press) in a menu: "back" for OpuaInput_CampMenuPad below.
    if (ui && kb.latched[kMouseRight]) g_backClickFrame.store(kb.frame + 1, std::memory_order_relaxed);
    const bool mouseShake = h(Shake) && !(ui && rmb);
    KbSample s;
    if (h(Attack) || h(Interact) || m.A) s.hold |= kA;
    if (h(Jump) || h(Back) || (ui && rmb) || m.B) s.hold |= kB;
    if (dashC || m.C || (ui && h(Dodge))) s.hold |= kC;   // in menus the dodge key is C
    if (h(LockOn) || m.Z) s.hold |= kZ;
    if (h(Look)) s.hold |= k1;
    if (m.PLUS) s.hold |= kPlus;
    if (h(MinusBtn) || h(CharSelect)) s.hold |= kMinus;
    // In menus and windows the movement keys also send the D-pad.
    if (h(DpadUp) || h(Item1) || (ui && h(MoveUp))) s.hold |= kUp;
    if (h(DpadLeft) || h(Item2) || (ui && h(MoveLeft))) s.hold |= kLeft;
    if (h(DpadDown) || h(Item3) || (ui && h(MoveDown))) s.hold |= kDown;
    if (h(DpadRight) || h(ItemPage) || (ui && h(MoveRight))) s.hold |= kRight;

    float x = (h(MoveRight) ? 1.f : 0.f) - (h(MoveLeft) ? 1.f : 0.f);
    float y = (h(MoveUp) ? 1.f : 0.f) - (h(MoveDown) ? 1.f : 0.f);
    const float len = std::sqrt(x * x + y * y);
    if (len > 1.f) { x /= len; y /= len; }
    if (kb.walk) { x *= 0.5f; y *= 0.5f; }   // half tilt (walk)
    s.sx = x;
    s.sy = y;
    s.shake = mouseShake && !ui;
    s.toolKey = h(Shake) && !ui;
    s.shakePulse = m.shake;
    s.nunchukShake = h(Struggle);
    s.mousePxX = kb.mouseDx;
    s.mousePxY = kb.mouseDy;
    kb.mouseDx = kb.mouseDy = 0;
    kb.frame++;
    kb.latched.fill(false);
    return s;
}

// Play app accelerations are in g in its remote frame (+y = pointing direction, +z = top face, rest (0, 0, 1)).
// KPAD's frame reads (0, -1, 0) for a remote held level and pointing at the screen (fishing_motion.h kRest), so
// KPAD = (x, -z, -y).
struct Vec3 { float x, y, z; };
Vec3 PlayToKpad(float x, float y, float z) { return {x, -z, -y}; }

// Held shake: a 6 Hz swing peaking near 3.7 g, far above WiiMotion's 1.1 g motion threshold (8004b350), so a held
// key keeps the remote in motion. A macro shake is one frame at 3.6 g.
Vec3 RemoteAccel(bool shaking, bool pulse, uint64_t frame) {
    const double t = static_cast<double>(frame) / 60.0;
    if (pulse) return PlayToKpad(0.f, 3.6f, 1.f);
    if (!shaking) return PlayToKpad(0.f, 0.f, 1.f);
    const float sw = static_cast<float>(std::sin(t * 2 * kPi * 6));
    return PlayToKpad(0.6f * sw, 3.2f * sw, 1.f + 1.8f * static_cast<float>(std::cos(t * 2 * kPi * 6)));
}
Vec3 NunchukAccel(bool shaking, uint64_t frame) {
    if (!shaking) return PlayToKpad(0.f, 0.f, 1.f);
    const double t = static_cast<double>(frame) / 60.0;
    return PlayToKpad(0.f, 3.2f * static_cast<float>(std::sin(t * 2 * kPi * 6)),
                      1.f + 1.8f * static_cast<float>(std::cos(t * 2 * kPi * 6)));
}

// ---------------------------------------------------------------------------------------------------------------
// Script and gamepad
// ---------------------------------------------------------------------------------------------------------------
struct ScriptEvent {
    int64_t gate = -1;   // BattleCamera mode the time is relative to; -1 = first KPADRead
    double at = 0, dur = 0.15;
    uint32_t buttons = 0;
    float sx = 0, sy = 0;
    bool stick = false, shake = false, wheel = false;
    float mdx = 0, mdy = 0;  // MDX= / MDY=: mouse movement in pixels per frame while the event is active
    std::vector<int> keys;   // scheme input codes (KEY_* / MOUSE_*)
    std::string shot;        // SHOT=<name>: ask tools/run.ps1 for a screenshot (a request file in OPUA_SHOT_DIR)
    bool shotFired = false;
};

struct State {
    bool init = false;
    std::chrono::steady_clock::time_point start;
    std::vector<ScriptEvent> script;
    std::vector<bool> wheelFired;
    std::map<uint32_t, double> modeEntered;   // BattleCamera mode -> first time seen (s since first KPADRead)
    uint32_t lastHold = 0;
    bool lastUi = false;
    bool trace = false;
    float lastAccValue = 1.f;
    SDL_Gamepad* pad = nullptr;
} g;

uint32_t ParseButton(const std::string& t, ScriptEvent& e) {
    if (t == "A") return kA; if (t == "B") return kB; if (t == "1") return k1; if (t == "2") return k2;
    if (t == "PLUS" || t == "+") return kPlus; if (t == "MINUS" || t == "-") return kMinus; if (t == "HOME") return kHome;
    if (t == "UP") return kUp; if (t == "DOWN") return kDown; if (t == "LEFT") return kLeft; if (t == "RIGHT") return kRight;
    if (t == "Z") return kZ; if (t == "C") return kC;
    if (t == "SHAKE") { e.shake = true; return 0; }
    if (t == "WHEEL") { e.wheel = true; return 0; }
    if (t.rfind("SHOT=", 0) == 0) { e.shot = t.substr(5); return 0; }
    if (t == "MOUSE_LEFT") { e.keys.push_back(kMouseLeft); return 0; }
    if (t == "MOUSE_MIDDLE") { e.keys.push_back(kMouseMiddle); return 0; }
    if (t == "MOUSE_RIGHT") { e.keys.push_back(kMouseRight); return 0; }
    if (t.rfind("KEY_", 0) == 0) {
        const SDL_Scancode sc = SDL_GetScancodeFromName(t.c_str() + 4);
        if (sc != SDL_SCANCODE_UNKNOWN) { e.keys.push_back(sc); return 0; }
    }
    if (t.rfind("SX=", 0) == 0) { e.stick = true; e.sx = std::strtof(t.c_str() + 3, nullptr); return 0; }
    if (t.rfind("SY=", 0) == 0) { e.stick = true; e.sy = std::strtof(t.c_str() + 3, nullptr); return 0; }
    if (t.rfind("MDX=", 0) == 0) { e.mdx = std::strtof(t.c_str() + 4, nullptr); return 0; }
    if (t.rfind("MDY=", 0) == 0) { e.mdy = std::strtof(t.c_str() + 4, nullptr); return 0; }
    RT_LOG(RT_TAG_HLE) << "[opua] OPUA_INPUT_SCRIPT: unknown token '" << t << "'" << std::endl;
    return 0;
}

void Init() {
    g.init = true;
    g.start = std::chrono::steady_clock::now();
    g.trace = std::getenv("OPUA_TRACE_INPUT") != nullptr;
    InitKeyboard();
    if (const char* s = std::getenv("OPUA_INPUT_SCRIPT")) {
        std::string all(s);
        size_t pos = 0;
        while (pos < all.size()) {
            size_t end = all.find(',', pos);
            if (end == std::string::npos) end = all.size();
            std::string item = all.substr(pos, end - pos);
            pos = end + 1;
            ScriptEvent e;
            if (item.size() > 2 && (item[0] == 'S' || item[0] == 's') && item.find('@') != std::string::npos) {
                const size_t at = item.find('@');   // S<hex mode>@<sec>:...
                e.gate = static_cast<int64_t>(std::strtoul(item.c_str() + 1, nullptr, 16));
                item = item.substr(at + 1);
            }
            size_t c1 = item.find(':');
            if (c1 == std::string::npos) continue;
            e.at = std::strtod(item.c_str(), nullptr);
            size_t c2 = item.find(':', c1 + 1);
            std::string buttons = item.substr(c1 + 1, (c2 == std::string::npos ? item.size() : c2) - c1 - 1);
            if (c2 != std::string::npos) e.dur = std::strtod(item.c_str() + c2 + 1, nullptr);
            size_t bp = 0;
            while (bp <= buttons.size()) {
                size_t be = buttons.find('+', bp);
                if (be == bp) be = buttons.find('+', bp + 1);   // a token that is itself '+'
                if (be == std::string::npos) be = buttons.size();
                const std::string tok = buttons.substr(bp, be - bp);
                if (!tok.empty()) e.buttons |= ParseButton(tok, e);
                bp = be + 1;
            }
            g.script.push_back(e);
        }
        g.wheelFired.assign(g.script.size(), false);
        RT_LOG(RT_TAG_HLE) << "[opua] input script: " << g.script.size() << " event(s)" << std::endl;
    }
}

void OpenGamepad() {
    if (g.pad) return;
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    if (ids && count > 0) {
        g.pad = SDL_OpenGamepad(ids[0]);
        if (g.pad) RT_LOG(RT_TAG_HLE) << "[opua] virtual Wii Remote reads gamepad '" << SDL_GetGamepadName(g.pad) << "'" << std::endl;
    }
    SDL_free(ids);
}

struct Sample {
    uint32_t hold = 0;
    float sx = 0, sy = 0;
    bool shake = false, shakePulse = false, nunchukShake = false;
    bool toolKey = false, padShake = false;   // see KbSample::toolKey; padShake = the gamepad's right shoulder
    bool ui = false;
    bool scriptMouse = false;   // an OPUA_INPUT_SCRIPT MDX / MDY event moved the mouse this frame
    double mousePxX = 0, mousePxY = 0;
};

Sample Poll() {
    Sample s;
    const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - g.start).count();
    const uint32_t mode = CameraMode();
    if (mode != 0xFFFFFFFFu) g.modeEntered.emplace(mode, t);
    // Fishing runs its own camera (mode 4), but its keys are field keys (RMB hooks, Space reels in): fishing_pc.cpp.
    s.ui = !FieldCamera() && !OpuaFishing::Active();

    // Script events: Wii buttons go straight into the sample; KEY_/MOUSE_/WHEEL tokens go through the scheme.
    std::array<bool, kCodeCount> scriptKeys{};
    int scriptWheel = 0;
    for (size_t i = 0; i < g.script.size(); ++i) {
        ScriptEvent& e = g.script[i];
        double base = 0;
        if (e.gate >= 0) {
            const auto it = g.modeEntered.find(static_cast<uint32_t>(e.gate));
            if (it == g.modeEntered.end() || mode != static_cast<uint32_t>(e.gate)) continue;
            base = it->second;
        }
        if (t >= base + e.at && t < base + e.at + e.dur) {
            s.hold |= e.buttons;
            if (e.stick) { s.sx += e.sx; s.sy += e.sy; }
            if (e.shake) s.shakePulse = true;
            if (e.mdx != 0 || e.mdy != 0) {
                std::lock_guard<std::mutex> l(kb.m);
                kb.mouseDx += e.mdx;
                kb.mouseDy += e.mdy;
                s.scriptMouse = true;
            }
            for (int c : e.keys) scriptKeys[c] = true;
            if (e.wheel && !g.wheelFired[i]) { scriptWheel++; g.wheelFired[i] = true; }
            if (!e.shot.empty() && !e.shotFired) {
                e.shotFired = true;
                if (const char* dir = std::getenv("OPUA_SHOT_DIR")) {
                    const std::string path = std::string(dir) + "/" + e.shot;
                    if (FILE* f = std::fopen(path.c_str(), "wb")) std::fclose(f);
                }
            }
        }
    }

    const KbSample k = ReadKeyboard(s.ui, scriptKeys, scriptWheel);
    s.hold |= k.hold;
    s.sx += k.sx;
    s.sy += k.sy;
    s.shake |= k.shake;
    s.shakePulse |= k.shakePulse;
    s.nunchukShake |= k.nunchukShake;
    s.toolKey = k.toolKey;
    s.mousePxX = k.mousePxX;
    s.mousePxY = k.mousePxY;

    OpenGamepad();
    if (g.pad) {
        auto b = [](SDL_GamepadButton x) { return SDL_GetGamepadButton(g.pad, x); };
        if (b(SDL_GAMEPAD_BUTTON_SOUTH)) s.hold |= kA;
        if (b(SDL_GAMEPAD_BUTTON_EAST)) s.hold |= kB;
        if (b(SDL_GAMEPAD_BUTTON_WEST)) s.hold |= k1;
        if (b(SDL_GAMEPAD_BUTTON_NORTH)) s.hold |= k2;
        if (b(SDL_GAMEPAD_BUTTON_START)) s.hold |= kPlus;
        if (b(SDL_GAMEPAD_BUTTON_BACK)) s.hold |= kMinus;
        if (b(SDL_GAMEPAD_BUTTON_GUIDE)) s.hold |= kHome;
        if (b(SDL_GAMEPAD_BUTTON_DPAD_UP)) s.hold |= kUp;
        if (b(SDL_GAMEPAD_BUTTON_DPAD_DOWN)) s.hold |= kDown;
        if (b(SDL_GAMEPAD_BUTTON_DPAD_LEFT)) s.hold |= kLeft;
        if (b(SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) s.hold |= kRight;
        if (b(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER)) s.hold |= kC;
        if (b(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)) { s.shake = true; s.padShake = true; }
        if (SDL_GetGamepadAxis(g.pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 16000) s.hold |= kZ;
        const float ax = SDL_GetGamepadAxis(g.pad, SDL_GAMEPAD_AXIS_LEFTX) / 32767.0f;
        const float ay = -SDL_GetGamepadAxis(g.pad, SDL_GAMEPAD_AXIS_LEFTY) / 32767.0f;
        if (std::fabs(ax) > 0.15f) s.sx += ax;
        if (std::fabs(ay) > 0.15f) s.sy += ay;
    }
    const float mag = std::sqrt(s.sx * s.sx + s.sy * s.sy);
    if (mag > 1.0f) { s.sx /= mag; s.sy /= mag; }
    return s;
}

void WriteF32(uint32_t at, float v) {
    uint32_t bits;
    std::memcpy(&bits, &v, 4);
    Memory::Write32(at, bits);
}

float ReadF32(uint32_t at) {
    const uint32_t bits = Memory::Read32(at);
    float v;
    std::memcpy(&v, &bits, 4);
    return v;
}

// ---------------------------------------------------------------------------------------------------------------
// Held tools: the pickaxe and the bug nets (ported from the UC1 / UC2 recompilations' ToolFrame). In the hand they
// swing on a WiiMotion gesture, not on a button: TOOL_GESTURE_NOTES. The held 6 Hz shake of the scheme trips the
// detectors at random, so while a tool is in the hand the shake key sends one clean gesture per stroke instead:
//   hold RMB (or L) and drag the mouse top to bottom: the 40 ms tip pull (0, +2.6, -1) g (OpuaFishing::RodJerk, the
//     fishing hook) -> detector 0 -> the overhead swing;
//   hold RMB and drag sideways: 15 ms at (+-0.8, -1, 1.5) g -> the sideways swings;
//   a click (released within 20 frames without a stroke) or the gamepad's right shoulder: the overhead swing.
// One swing per stroke: a long drag swings once; an upward drag rearms the overhead swing (chopping: down, up, down),
// a sideways swing rearms the other side (sweeping back and forth), a new press rearms all. While the key is held the
// camera holds still (MouseCameraFrame toolDrag); without it the mouse turns the camera as usual.
// ---------------------------------------------------------------------------------------------------------------
constexpr int kToolStrokePx = 40, kToolClickFrames = 20, kToolCooldown = 10;

struct Tool {
    OpuaFishing::MotionSource motion;
    bool keyPrev = false, padPrev = false, stroked = false;
    bool armed[4] = {true, true, true, true};  // per swing: a stroke fires once until it is rearmed
    double ax = 0, ay = 0;
    int pressFrames = 0, cooldown = 0;
    uint32_t lastHeld = 0;
    std::vector<OpuaFishing::V3> acc;
} tool;

// The pickaxe / net in the hand of the followed chara (BattleCamera +0x1C), 0 for none: its tool kind
// (CharaObj::GetToolKind 80028f30 = *(chara + 0x730) + 0x54) is the tool's item id (items.md): 1 Enhanced Pickaxe,
// 2 Pickaxe, 3 Enhanced Bug-Catcher Net, 4 Bug-Catcher Net (5..7 are the rods, which fishing_pc.cpp owns).
constexpr uint32_t kFirstToolItem = 1, kLastToolItem = 4;
uint32_t HeldTool() {
    try {
        const uint32_t cam = Memory::Read32(kBattleCameraPtr);
        const uint32_t ch = GuestPtr(cam) ? Memory::Read32(cam + 0x1C) : 0;
        const uint32_t tk = GuestPtr(ch) ? Memory::Read32(ch + 0x730) : 0;
        const uint32_t id = GuestPtr(tk) ? Memory::Read32(tk + 0x54) : 0;
        return id >= kFirstToolItem && id <= kLastToolItem ? id : 0;
    } catch (...) {
        return 0;
    }
}

// 1 overhead, 2 sideways with x < 0, 3 sideways with x > 0.
void ToolSwing(int rec) {
    using OpuaFishing::Timeline;
    if (rec == 1) tool.motion.Play(OpuaFishing::RodJerk());
    else tool.motion.Play(Timeline{{15, {rec == 3 ? 0.8f : -0.8f, -1.0f, 1.5f}}});
    tool.cooldown = kToolCooldown;
    if (g.trace) RT_LOG(RT_TAG_HLE) << "[opua] tool: swing " << rec << " (held " << tool.lastHeld << ")" << std::endl;
}

// Per KPADRead: true while a tool is in the hand and the field has the controls; fills n samples (oldest first).
bool ToolFrame(const Sample& s, int n) {
    const uint32_t held = s.ui ? 0 : HeldTool();
    if (held != tool.lastHeld) {
        if (g.trace) RT_LOG(RT_TAG_HLE) << "[opua] tool: held " << held << std::endl;
        tool.lastHeld = held;
        tool.keyPrev = tool.padPrev = tool.stroked = false;
        tool.ax = tool.ay = 0;
    }
    if (!held) return false;
    if (tool.cooldown > 0 && !tool.motion.Playing()) tool.cooldown--;
    const bool ready = !tool.motion.Playing() && tool.cooldown == 0;
    if (s.toolKey && !tool.keyPrev) {
        tool.ax = tool.ay = 0; tool.pressFrames = 0; tool.stroked = false;
        for (bool& a : tool.armed) a = true;
    }
    auto fire = [&](int rec) {
        ToolSwing(rec);
        tool.stroked = true;
        tool.armed[rec] = false;
        if (rec == 2) tool.armed[3] = true;
        if (rec == 3) tool.armed[2] = true;
        tool.ax = tool.ay = 0;
    };
    if (s.toolKey) {
        tool.pressFrames++;
        tool.ax += s.mousePxX;
        tool.ay += s.mousePxY;
        const double adx = std::fabs(tool.ax), ady = std::fabs(tool.ay);
        if (ady >= kToolStrokePx && ady > adx) {
            if (tool.ay > 0) { if (ready && tool.armed[1]) fire(1); else if (!tool.armed[1]) tool.ax = tool.ay = 0; }
            else { tool.armed[1] = true; tool.ax = tool.ay = 0; }   // the upstroke rearms
        } else if (adx >= kToolStrokePx && adx > ady) {
            const int rec = tool.ax > 0 ? 3 : 2;
            if (ready && tool.armed[rec]) fire(rec);
            else if (!tool.armed[rec]) tool.ax = tool.ay = 0;
        }
    } else if (tool.keyPrev && !tool.stroked && tool.pressFrames <= kToolClickFrames && ready) {
        ToolSwing(1);
    }
    if (s.padShake && !tool.padPrev && ready) ToolSwing(1);
    if (g.trace) {   // the leader's running action (ActionCtrl chara +0xC8, id +0x24; 0x12 = ItemUse, the swing)
        static uint32_t lastAction = 0xFFFFFFFFu;
        try {
            const uint32_t cam = Memory::Read32(kBattleCameraPtr);
            const uint32_t ch = GuestPtr(cam) ? Memory::Read32(cam + 0x1C) : 0;
            const uint32_t act = GuestPtr(ch) ? Memory::Read32(ch + 0xC8 + 0x24) : 0xFFFFFFFFu;
            if (act != lastAction) RT_LOG(RT_TAG_HLE) << "[opua] tool: leader action 0x" << std::hex << act << std::dec << std::endl;
            lastAction = act;
            if (s.toolKey != tool.keyPrev && GuestPtr(cam))   // the camera yaw when the swing key goes down / up
                RT_LOG(RT_TAG_HLE) << "[opua] tool: key " << (s.toolKey ? "down" : "up") << ", camera yaw 0x" << std::hex
                                   << (Memory::Read32(cam + 0x58) & 0xFFFFu) << std::dec << std::endl;
        } catch (...) {}
    }
    tool.keyPrev = s.toolKey;
    tool.padPrev = s.padShake;
    tool.motion.Frame(n, tool.acc);
    return true;
}

// ---------------------------------------------------------------------------------------------------------------
// Mouse camera (the Play tab's mouse look, play/camera.js; not in the game). KPADRead turns this frame's mouse
// movement into a yaw / pitch delta; the wrappers of the follow camera's update (mode 0, 8000a83c) and the
// first-person camera's update (mode 1, 8000bedc) add it to the BattleCamera angles before the game's own rotation
// step, so the game's clamp, eye placement and floor checks still run after it.
//   BattleCamera (*(0x80449FA8)): +0x54 pitch (stored negated: eye above the look-at = 0x10000 - n), +0x58 yaw, both
//   s32 BAM (0x10000 = 360 deg) masked to 0..0xFFFF (BattleCamera::PosToPolar 8000f368: yaw = atan2 of (eye - look-at)
//   x / z, pitch = -atan of its y), +0x5C distance; +0x10 flags: 1 = reset to behind the player, 0x1000 / 0x10000 =
//   recenter request, 0x2000 = no automatic yaw swing and no pitch return while the player moves (tested at 8000b59c /
//   8000b628 in mode 0), 0x10000000 = script locked; +0x7C > 0 = a recenter is interpolating, +0xA8 != 0 = a mode
//   blend runs (8000fb54), +0x1C = the followed chara. BattleCamera::Update clears 0x2000 after the mode update
//   (80008cc0), so the wrapper sets it again every frame it wants the swing held.
//   Pitch limit (the game's own +-limit clamp: 8000b7c4 / 8000b7ec in mode 0, 8000c5b8 in
//   mode 1): *(*(0x80449FB4) + 0x44) for [solo]
//   (limit_x_angle = 85 in chara/camera.ini), +0x78 for [subject] (30). Look-at height: [solo] offset y at +0x1C (1.5).
//   ^[inferred: the field offsets of the parameter block follow the camera.ini key order; the two limits are the
//   fields the mode 0 / mode 1 clamps read]
// Off in menus (ui) and in every other camera mode (fishing uses mode 4): there the game's own camera runs untouched.
// As in the Play tab, a mouse movement holds the automatic swing (flag 0x2000) for 1.5 s. The game's slope pitch push
// (mode 0, the floor-height pitch term between 8000b628 and
// the clamp) is not gated by that flag and still runs.
// Not ported from UC2: the ground zoom (UC2 capped GWCameraManager +0x238 after UpdateRotation; OPUA eases +0x5C
// inside the same mode function, so there is no point between the rotation step and the eye placement to hook).
// Instead the mouse may lower the follow camera only until the eye at the current distance would reach 0.6 under
// the look-at height (at most 30 deg under the horizon).
// ---------------------------------------------------------------------------------------------------------------
constexpr int kMouseHoldFrames = 90;
constexpr double kBamPerRad = 65536.0 / (2 * kPi);
constexpr int32_t kMouseLowLimit = 0x1555;   // 30 deg under the horizon at most (Solo); Subject keeps its row limit
constexpr float kFloorGap = 0.6f;

struct MouseCam {
    std::atomic<int32_t> dyaw{0}, dpitch{0};   // pending BAM deltas for the next camera update
    std::atomic<int> hold{0};                  // frames left of the held automatic swing
    double fracYaw = 0, fracPitch = 0;         // sub-BAM remainders
    uint64_t lastLog = 0;
} mcam;

// One frame's delta at a time: a delta the camera did not take (blend, recenter, a script camera) is dropped, not
// saved up for later. The first frames after the capture starts are skipped (the switch to relative mode can report
// the cursor's jump as motion).
void MouseCameraFrame(const Sample& s, bool toolDrag) {
    static bool wasCaptured = false;
    static int settle = 0;
    const bool captured = kb.captured.load(std::memory_order_relaxed);
    if (captured && !wasCaptured) settle = 2;
    wasCaptured = captured;
    const bool on = !s.ui && RuntimeConfigFile::MouseCamera(true) && (captured || s.scriptMouse);
    mcam.dyaw = 0;
    mcam.dpitch = 0;
    if (on && toolDrag) {   // the drag is the tool's swing (ToolFrame): the camera holds still, the held auto swing runs out
        if (mcam.hold > 0) mcam.hold--;
        mcam.fracYaw = mcam.fracPitch = 0;
        return;
    }
    if (!on) {
        mcam.hold = 0;
        mcam.fracYaw = mcam.fracPitch = 0;
        return;
    }
    if (settle > 0 && !s.scriptMouse) { settle--; return; }
    if (s.mousePxX == 0 && s.mousePxY == 0) {
        if (mcam.hold > 0) mcam.hold--;
        return;
    }
    const double k = kLookRadPerPx * RuntimeConfigFile::MouseCameraSensitivity(1.0f) * kBamPerRad;
    const double inv = RuntimeConfigFile::MouseCameraInvertY(false) ? -1.0 : 1.0;
    // play/camera.js: yaw -= dx, pitch (elevation) += dy. The game's yaw is the bearing look-at -> eye like the
    // port's; its pitch is the negated elevation. ^[inferred: same sign as UC2's GWCameraManager, from PosToPolar
    // 8000f368; the turning direction on screen is not checked on OPUA]
    mcam.fracYaw += -s.mousePxX * k;
    mcam.fracPitch += -s.mousePxY * k * inv;
    const int32_t iy = static_cast<int32_t>(mcam.fracYaw), ip = static_cast<int32_t>(mcam.fracPitch);
    mcam.fracYaw -= iy;
    mcam.fracPitch -= ip;
    mcam.dyaw = iy;
    mcam.dpitch = ip;
    mcam.hold = kMouseHoldFrames;
}

// Pitch for a mouse step, as an orbit camera does it: the delta is added in signed space (stored pitch s > 0 = eye
// below the look-at), then held at the limits instead of wrapping. A pitch the game itself put past a limit is left
// alone; the mouse only cannot push it further out.
uint32_t StepPitch(uint32_t pitch0, int32_t dp, int32_t up, int32_t down) {
    const int32_t v0 = static_cast<int32_t>(pitch0 & 0xFFFFu);
    const int64_t s0 = v0 <= 0x8000 ? v0 : v0 - 0x10000;
    int64_t s = s0 + dp;
    if (dp > 0 && s > down) s = std::max<int64_t>(down, s0);
    if (dp < 0 && s < -up) s = std::min<int64_t>(-up, s0);
    s = std::clamp<int64_t>(s, -0x4000, 0x4000);
    return static_cast<uint32_t>(s) & 0xFFFFu;
}

// Mouse low limit of the follow camera: the eye at distance d stays kFloorGap above the floor under a look-at
// offY above the feet.
int32_t SoloLowLimit(uint32_t params, uint32_t cam) {
    float offY = GuestPtr(params) ? ReadF32(params + 0x1C) : 1.5f;
    if (!std::isfinite(offY) || offY <= kFloorGap + 0.1f || offY > 10.f) offY = 1.5f;
    float dist = ReadF32(cam + 0x5C);
    if (!std::isfinite(dist) || dist <= 0.1f || dist > 100.f) dist = 3.3f;
    const double r = std::min(1.0, static_cast<double>(offY - kFloorGap) / dist);
    return std::min(kMouseLowLimit, static_cast<int32_t>(std::asin(r) * kBamPerRad));
}

// Adds the pending delta to the camera's angles when the mode update is about to rotate it freely; returns true when
// it did (or would have, with no delta).
bool ApplyMouseCamera(uint32_t cam, bool solo) {
    const int32_t dy = mcam.dyaw.exchange(0), dp = mcam.dpitch.exchange(0);
    if (!GuestPtr(cam) || Memory::Read32(kBattleCameraPtr) != cam) return false;
    const uint32_t flags = Memory::Read32(cam + 0x10);
    if (Memory::Read32(cam + 0x1C) == 0 || Memory::Read32(cam + 0xA8) != 0 ||
        static_cast<int32_t>(Memory::Read32(cam + 0x7C)) > 0 || (flags & (1u | 0x1000u | 0x10000u | 0x10000000u)))
        return false;
    if (dy == 0 && dp == 0) return true;
    const uint32_t params = Memory::Read32(kCameraParamPtr);
    const int32_t limit = GuestPtr(params) ? static_cast<int32_t>(Memory::Read32(params + (solo ? 0x44u : 0x78u)))
                                           : (solo ? 0x3C71 : 0x1555);
    const int32_t up = limit > 0 && limit < 0x4000 ? limit : (solo ? 0x3C71 : 0x1555);
    uint32_t yaw0 = Memory::Read32(cam + 0x58), pitch0 = Memory::Read32(cam + 0x54);
    // A pitch past the vertical is first rewritten as the same eye position: elevation 180 deg - p seen from
    // yaw + 180 deg, so StepPitch's +-90 deg clamp does not turn the first step into a straight overhead view.
    {
        const int32_t v = static_cast<int32_t>(pitch0 & 0xFFFFu);
        const int32_t sp = v <= 0x8000 ? v : v - 0x10000;
        if (sp > 0x4000 || sp < -0x4000) {
            pitch0 = static_cast<uint32_t>((sp > 0 ? 0x8000 : -0x8000) - sp) & 0xFFFFu;
            yaw0 = (yaw0 + 0x8000u) & 0xFFFFu;
        }
    }
    const uint32_t yaw = (yaw0 + static_cast<uint32_t>(dy)) & 0xFFFFu;
    const uint32_t pitch = StepPitch(pitch0, dp, up, solo ? std::min(up, SoloLowLimit(params, cam)) : up);
    Memory::Write32(cam + 0x58, yaw);
    Memory::Write32(cam + 0x54, pitch);
    if (g.trace && kb.frame - mcam.lastLog >= 30) {
        mcam.lastLog = kb.frame;
        RT_LOG(RT_TAG_HLE) << "[opua] mouse camera (" << (solo ? "solo" : "subject") << "): yaw 0x" << std::hex << yaw0
                           << " -> 0x" << yaw << " pitch 0x" << pitch0 << " -> 0x" << pitch << std::dec << " dist "
                           << ReadF32(cam + 0x5C) << std::endl;
    }
    return true;
}

} // namespace

// BattleCamera mode 0 update (r3 = the BattleCamera): the follow camera.
extern "C" void OpuaMouseCam_SoloUpdate(CpuContext* ctx) {
    const uint32_t cam = ctx->gpr[3];
    g_fieldCamFrame.store(kb.frame + 1, std::memory_order_relaxed);
    try {
        if (ApplyMouseCamera(cam, true) && mcam.hold.load() > 0)
            Memory::Write32(cam + 0x10, Memory::Read32(cam + 0x10) | 0x2000u);
    } catch (...) {}
    GuestFunctions::NextTranslation(kSoloUpdate)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x8000A83C, OpuaMouseCam_SoloUpdate, "OpuaMouseCam_SoloUpdate");  /*uc2:804CAE14*/

// BattleCamera mode 1 update (r3 = the BattleCamera): the first-person camera.
extern "C" void OpuaMouseCam_SubjectUpdate(CpuContext* ctx) {
    g_fieldCamFrame.store(kb.frame + 1, std::memory_order_relaxed);
    try { ApplyMouseCamera(ctx->gpr[3], false); } catch (...) {}
    GuestFunctions::NextTranslation(kSubjectUpdate)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x8000BEDC, OpuaMouseCam_SubjectUpdate, "OpuaMouseCam_SubjectUpdate");  /*uc2:804CC718*/

// WiiMotion::Update(wm = r3) 8004b754 /*uc2:800269a0*/: traces (OPUA_TRACE_INPUT) every gesture byte (wm +0x1320) it
// publishes while a pickaxe / net is in the hand, so a scripted swing shows whether the game took it.
extern "C" void OpuaTool_WiiMotionUpdate(CpuContext* ctx) {
    const uint32_t wm = ctx->gpr[3];
    GuestFunctions::NextTranslation(MKW_GADDR(8004B754))(ctx);
    if (!g.trace || !tool.lastHeld) return;
    try {
        const uint32_t gesture = GuestPtr(wm) ? Memory::Read8(wm + 0x1320) : 0;
        if (gesture)
            RT_LOG(RT_TAG_HLE) << "[opua] tool: gesture " << gesture << " published (wm 0x" << std::hex << wm << std::dec
                               << ", held " << tool.lastHeld << ")" << std::endl;
    } catch (...) {}
}
REGISTER_NATIVE_WRAPPER_AS(0x8004B754, OpuaTool_WiiMotionUpdate, "OpuaTool_WiiMotionUpdate");

// BattleCamera mode 7 update 8000db50 (table 80360394 entry 7; r3 = the BattleCamera): the lock-on camera.
// LockOn::Update 800101f4 switches to it on a Z trigger with a target (BattleCamera_SetMode(cam, 7), chara +0x50 |=
// 0x40000) and back to mode 0 on release. The player keeps the field while locked on: the game dashes
// (CharaObj::CheckDashStart 80020088 has no lock-on test; the run movement 8001fb70 faces the target), strafes
// (8001eb44, motions 0x12 / 0x15) and dodges then, so the keyboard keeps the field scheme (Shift tap = A + B dodge,
// Shift held = the C dash). Before, only modes 0 / 1 counted and locking on switched the keyboard to the menu scheme.
// The mouse does not turn this camera: it follows the target.
// OPUA_HLE_LOCKON_FIELD=0 turns this off (the old behaviour: lock-on switched the keyboard to the menu scheme).
bool LockOnCountsAsField() {
    static const bool on = [] { const char* v = std::getenv("OPUA_HLE_LOCKON_FIELD"); return !(v && v[0] == '0'); }();
    return on;
}
extern "C" void OpuaInput_LockOnCameraUpdate(CpuContext* ctx) {
    if (LockOnCountsAsField()) g_fieldCamFrame.store(kb.frame + 1, std::memory_order_relaxed);
    GuestFunctions::NextTranslation(MKW_GADDR(8000DB50))(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x8000DB50, OpuaInput_LockOnCameraUpdate, "OpuaInput_LockOnCameraUpdate");

// Modes 7 and 8 share that update: BattleCamera_SetMode 80009158 gives both the table row at 803603e8 (8000db50).
// The empty update 8000f364 (blr, row 803603f4) is mode 9, the camp menu camera, not a lock-on mode. Until
// 2026-12-11 this file wrapped it as "lock-on near" and counted it as field, so the camp menu, its content windows
// (Development, Storehouse, ...) and their Yes / No boxes got the field scheme: right click was a Remote shake
// instead of B and Esc was + instead of B. Mode 9 now stays "ui".

// ---------------------------------------------------------------------------------------------------------------
// Right click = back, where B alone does not go back.
// The camp menu (WindowCampMenu.cpp; built by 800f93ac, task update 800f9c80 -> pad handler 800f9c8c, r3 = the
// menu) has 11 rows {text +0x150, widget +0x154} 8 bytes apart (800fb3a8); row 10 is "Back" (widget handle at
// +0x1A4, event-4 callback 800fc82c from the table 80355e00: it calls the close callback +0x1B4(+0x1B0, 0, 10, 0)
// and starts the close, 800fae9c). The pad handler only moves the cursor to Back on a B trigger (when +0x23, "a
// content window is open", is clear) and toggles the camp backdrop (800f9edc) on 1. So on the Wii, B then A
// leaves the camp; here a right click leaves it at once: after the game's own handler ran (B already put the
// cursor on Back), the wrapper fires Back's callback as the A press would. Content windows (Development = WindowCamp
// 801073ac mode 2, update 800fed10) and the Yes / No box (WindowChoices 800ca294, which puts the cursor on No and
// binds B to No: 802b8590(No, 0x20)) already go back / pick No on B, so the right click (B in menus) is enough there.
// OPUA_HLE_RCLICK_BACK=0 turns the camp shortcut off.
// ---------------------------------------------------------------------------------------------------------------
static bool RightClickBackOn() {
    static const bool on = [] { const char* v = std::getenv("OPUA_HLE_RCLICK_BACK"); return !(v && v[0] == '0'); }();
    return on;
}

extern "C" void OpuaInput_CampMenuPad(CpuContext* ctx) {
    const uint32_t menu = ctx->gpr[3];
    const CpuContext caller = *ctx;
    GuestFunctions::NextTranslation(MKW_GADDR(800F9C8C))(ctx);
    const uint64_t click = g_backClickFrame.load(std::memory_order_relaxed);
    if (!RightClickBackOn() || click == 0 || click != kb.frame || !GuestPtr(menu)) return;
    g_backClickFrame.store(0, std::memory_order_relaxed);
    try {
        static const uint32_t kMenuBusy = OpuaText::Japanese() ? 0x22 : 0x23;  // RIPJAF 800f4b44 / RIPEAF 800f9c8c
        const uint32_t back = Memory::Read32(menu + 0x1A4);    // row 10's widget handle
        const uint32_t group = Memory::Read32(menu + 0x18);    // the rows' widget group handle
        if (Memory::Read8(menu + kMenuBusy) != 0 || !GuestPtr(back) || !GuestPtr(group)) return;
        const uint32_t groupObj = Memory::Read32(group), backObj = Memory::Read32(back);
        // The row callbacks' own guard (800fbab4 / 800fc82c's callers): neither the group nor the row is locked.
        if (!GuestPtr(groupObj) || !GuestPtr(backObj) || Memory::Read8(groupObj + 0xB4) != 0 ||
            Memory::Read8(backObj + 0xB4) != 0)
            return;
        OpuaGuest::Call(caller, MKW_GADDR(800FC82C), {back});
        if (g.trace) RT_LOG(RT_TAG_HLE) << "[opua] right click: camp menu Back" << std::endl;
    } catch (...) {}
}
REGISTER_NATIVE_WRAPPER_AS(0x800F9C8C, OpuaInput_CampMenuPad, "OpuaInput_CampMenuPad");

// WPADProbe 802cb554 /*uc2:802d0e00*/: channel 0 has a remote with a Nunchuk (WPAD_DEV_FREESTYLE = 1), the others
// nothing. ALPadWii::Read 80283228 stores the type at pad +0x4320 and ConvertKpadToRaw reads the stick only for 1.
extern "C" int32_t WPADProbe_OPUA(uint32_t chan, uint32_t typePtr) {
    if (chan != 0) {
        if (typePtr) Memory::Write32(typePtr, 0xFD);  // WPAD_DEV_NOT_FOUND
        return -1;                                     // WPAD_ERR_NO_CONTROLLER
    }
    if (typePtr) Memory::Write32(typePtr, 1);
    return 0;
}
PPC_NATIVE_OVERRIDE(802CB554, WPADProbe_OPUA, int32_t, (uint32_t chan, uint32_t typePtr), (chan, typePtr));  /*uc2:802D0E00*/

// KPADRead 801c9e58 /*uc2:8031225c*/ (chan, buf, length; returns the sample count): one call per game frame from
// ALPadWii::Read for channel 0 (length 16), and one KPADRead(0, stack buffer of 0x88 bytes, 1) at boot (802866b0,
// right after KPADInit 801ca570). It returns about 3.3 samples a call (10 every 3 frames), as the real remote's
// 200 Hz KPAD does: WiiMotion::Update 8004b754 runs once per sample of the last read, so the accelerometer has to
// arrive at the game's rate. Sample 0 is the newest; every sample carries the same buttons and stick.
// Test aid: OPUA_TEST_LOCKON="<from>,<to>" (seconds since the first KPADRead) holds the lock-on state on the leader
// itself, for checking the input scheme while locked on where no enemy is in reach: BattleCamera +0x44 mode 7 and its
// update member +0x38..+0x40 = the table 80360394 entry {0, -1, 8000db50} (what BattleCamera_SetMode stores), +0x34
// the target, the leader's +0x50 |= 0x40000 (LockOn::Update's locked flag) and +0x774 the target. Mode 8 (near) is
// left alone. Afterwards mode 0 {0, -1, 8000a83c}, the flag and the targets are cleared.
void TestLockOn() {
    static const char* env = std::getenv("OPUA_TEST_LOCKON");
    if (!env) return;
    static double from = -1, to = -1;
    if (from < 0) { from = std::atof(env); const char* c = std::strchr(env, ','); to = c ? std::atof(c + 1) : from + 10; }
    static bool active = false;
    const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - g.start).count();
    try {
        const uint32_t cam = Memory::Read32(kBattleCameraPtr);
        const uint32_t cm = Memory::Read32(MKW_GADDR(80449FD8));
        const uint32_t leader = GuestPtr(cm) ? Memory::Read32(cm + 0x8C) : 0;
        if (!GuestPtr(cam) || !GuestPtr(leader)) return;
        auto setMode = [&](uint32_t mode, uint32_t fn) {
            Memory::Write32(cam + 0x44, mode);
            Memory::Write32(cam + 0x38, 0);
            Memory::Write32(cam + 0x3C, 0xFFFFFFFFu);
            Memory::Write32(cam + 0x40, fn);
        };
        if (t >= from && t < to) {
            const uint32_t mode = Memory::Read32(cam + 0x44);
            if (mode != 7 && mode != 8) setMode(7, MKW_GADDR(8000DB50));
            Memory::Write32(cam + 0x34, leader);
            Memory::Write32(leader + 0x50, Memory::Read32(leader + 0x50) | 0x40000u);
            Memory::Write32(leader + 0x774, leader);
            if (!active) RT_LOG(RT_TAG_HLE) << "[opua] test lock-on: camera mode 7 on the leader" << std::endl;
            active = true;
            // The leader's running action (ActionCtrl chara +0xC8, id at +0x24 as 80015e58 reads it) and SP current.
            static uint32_t lastAction = 0xFFFFFFFFu;
            const uint32_t action = Memory::Read32(leader + 0xC8 + 0x24);
            if (action != lastAction) {
                const uint32_t arr = Memory::Read32(Memory::Read32(leader + 0x30) + 0x14);
                const double sp = GuestPtr(arr) ? static_cast<int32_t>(Memory::Read32(arr + 0x18 + 4)) / 4096.0 : -1;
                RT_LOG(RT_TAG_HLE) << "[opua] test lock-on: t=" << t << " action " << action << " SP " << sp << " mode "
                                   << Memory::Read32(cam + 0x44) << std::endl;
                lastAction = action;
            }
        } else if (active) {
            setMode(0, MKW_GADDR(8000A83C));
            Memory::Write32(cam + 0x34, 0);
            Memory::Write32(leader + 0x50, Memory::Read32(leader + 0x50) & ~0x40000u);
            Memory::Write32(leader + 0x774, 0);
            RT_LOG(RT_TAG_HLE) << "[opua] test lock-on: released" << std::endl;
            active = false;
        }
    } catch (...) {}
}

extern "C" int32_t KPADRead_OPUA(uint32_t chan, uint32_t buf, uint32_t length) {
    if (!g.init) Init();
    if (chan != 0 || buf == 0 || length == 0) return 0;
    static double sampleAcc = 0;
    sampleAcc += OpuaFishing::kSamplesPerFrame;
    int n = static_cast<int>(sampleAcc);
    sampleAcc -= n;
    n = std::clamp(n, 1, static_cast<int>(std::min<uint32_t>(length, 16)));
    const Sample s = Poll();
    uint32_t hold = s.hold;
    OpuaDev::Tick();  // Cheats > General: Freeze Enemies (dev_pages.cpp)
    TestLockOn();

    // Fishing owns A, B, D-pad Right and the accelerometer while the player fishes (fishing_pc.cpp, the Cruise PC
    // fishing controls): the cast key is anything that sends A, the hook key a shake, the quit key B.
    static uint32_t lastPhysHold = 0;
    static bool lastShake = false;
    OpuaFishing::PadIn fin;
    fin.cast = (s.hold & kA) != 0;
    fin.quitEdge = (s.hold & kB) && !(lastPhysHold & kB);
    fin.hookEdge = (s.shake && !lastShake) || s.shakePulse;
    fin.sx = s.sx;
    fin.sy = s.sy;
    lastPhysHold = s.hold;
    lastShake = s.shake;
    static std::vector<OpuaFishing::V3> fishAcc;
    OpuaFishing::PadOut fo;
    const bool fishing = OpuaFishing::Frame(fin, n, fishAcc, fo);
    if (fishing) {
        hold &= ~(kA | kB);
        if (fo.A) hold |= kA;
        if (fo.B) hold |= kB;
        if (fo.right) hold |= kRight;
    }

    // A held pickaxe / net owns the shake key and the accelerometer (ToolFrame). The mouse turns the camera unless the
    // shake key is held: then its drag is the swing and the camera holds still.
    const bool toolOn = !fishing && ToolFrame(s, n);
    MouseCameraFrame(s, toolOn && s.toolKey);
    const Vec3 ra = RemoteAccel(s.shake && !fishing && !toolOn, s.shakePulse && !fishing && !toolOn, kb.frame);
    const Vec3 na = NunchukAccel(s.nunchukShake, kb.frame);
    std::vector<Vec3> acc(static_cast<size_t>(n), ra);
    if (fishing)
        for (int i = 0; i < n; ++i)
            if (static_cast<size_t>(n - 1 - i) < fishAcc.size()) { const OpuaFishing::V3& f = fishAcc[n - 1 - i]; acc[i] = {f.x, f.y, f.z}; }
    if (toolOn)
        for (int i = 0; i < n; ++i)
            if (static_cast<size_t>(n - 1 - i) < tool.acc.size()) { const OpuaFishing::V3& f = tool.acc[n - 1 - i]; acc[i] = {f.x, f.y, f.z}; }
    // acc_speed (+0x1C) is |acc - previous sample|; WiiMotion::AnalyzeSample reads it with acc_value (+0x18).
    static Vec3 prevAcc{0.f, -1.f, 0.f};
    std::vector<float> speed(static_cast<size_t>(n), 0.f);
    for (int i = n - 1; i >= 0; --i) {   // oldest (n - 1) to newest (0)
        const Vec3& v = acc[i];
        speed[i] = std::sqrt((v.x - prevAcc.x) * (v.x - prevAcc.x) + (v.y - prevAcc.y) * (v.y - prevAcc.y) +
                             (v.z - prevAcc.z) * (v.z - prevAcc.z));
        prevAcc = v;
    }
    float raValue = 0;
    for (int i = 0; i < n; ++i) {
        const uint32_t e = buf + static_cast<uint32_t>(i) * kKpadStatusSize;
        for (uint32_t o = 0; o < kKpadStatusSize; o += 4) Memory::Write32(e + o, 0);
        Memory::Write32(e + 0x00, hold);
        Memory::Write32(e + 0x04, i == 0 ? hold & ~g.lastHold : 0);   // trig (the newest sample)
        Memory::Write32(e + 0x08, i == 0 ? g.lastHold & ~hold : 0);   // release
        const Vec3& v = acc[i];
        const float value = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        if (i == 0) raValue = value;
        WriteF32(e + 0x0C, v.x);
        WriteF32(e + 0x10, v.y);
        WriteF32(e + 0x14, v.z);
        WriteF32(e + 0x18, value);                     // acc_value
        WriteF32(e + 0x1C, speed[i]);                  // acc_speed
        // +0x20 pointer pos (0, 0) = the screen centre; +0x5E dpd_valid_fg 0: no pointer.
        Memory::Write8(e + 0x5C, 1);                   // dev_type: Nunchuk attached
        Memory::Write8(e + 0x5D, 0);                   // wpad_err: none
        WriteF32(e + 0x60, s.sx);                      // Nunchuk stick (ConvertKpadToRaw negates y)
        WriteF32(e + 0x64, s.sy);
        WriteF32(e + 0x68, na.x);                      // Nunchuk acc
        WriteF32(e + 0x6C, na.y);
        WriteF32(e + 0x70, na.z);
        WriteF32(e + 0x74, std::sqrt(na.x * na.x + na.y * na.y + na.z * na.z));  // Nunchuk acc_value
    }
    if (g.trace) {
        if (hold != g.lastHold || s.ui != g.lastUi)
            RT_LOG(RT_TAG_HLE) << "[opua] input hold=0x" << std::hex << hold << std::dec << " ui=" << s.ui
                               << " stick=(" << s.sx << "," << s.sy << ") camera mode " << CameraMode() << std::endl;
        if (raValue >= 3.0f && g.lastAccValue < 3.0f)
            RT_LOG(RT_TAG_HLE) << "[opua] input shake pulse acc_value=" << raValue << std::endl;
    }
    g.lastHold = hold;
    g.lastUi = s.ui;
    g.lastAccValue = raValue;
    return n;
}
PPC_NATIVE_OVERRIDE(801C9E58, KPADRead_OPUA, int32_t, (uint32_t chan, uint32_t buf, uint32_t length), (chan, buf, length));  /*uc2:8031225C*/

// Mouse camera capture, once per presented frame from settings_overlay::Draw (the thread that pumps SDL events, so
// the SDL window calls are safe): relative mouse mode while the field has the controls (the follow / first-person
// camera runs: the scheme's "ui" flag is clear), the game window has the keyboard focus, the runtime overlay does not
// own input and Alt is not held. Menus get the cursor back.
void OpuaInput_UpdateMouseCapture() {
    static SDL_Window* captured = nullptr;
    SDL_Window* focus = SDL_GetKeyboardFocus();
    const bool alt = (SDL_GetModState() & SDL_KMOD_ALT) != 0;
    const bool field = kb.watching && RuntimeConfigFile::MouseCamera(true) && !InputBindings::InputBlocked() &&
                       !kb.ui.load(std::memory_order_relaxed) && !alt;
    // Test switch OPUA_MOUSE_CAPTURE=0: never capture (scripted runs keep the desktop's mouse; MDX / MDY still turn
    // the camera).
    static const bool noCapture = [] { const char* e = std::getenv("OPUA_MOUSE_CAPTURE"); return e && e[0] == '0'; }();
    const bool want = field && focus && !noCapture;
    static bool noFocusLogged = false;
    if (g.trace && field && !focus && !noFocusLogged) {
        noFocusLogged = true;
        RT_LOG(RT_TAG_HLE) << "[opua] mouse camera: field, but the window has no keyboard focus (not captured)" << std::endl;
    }
    if (want && captured != focus) {
        if (captured) SDL_SetWindowRelativeMouseMode(captured, false);
        captured = SDL_SetWindowRelativeMouseMode(focus, true) ? focus : nullptr;
        if (g.trace) RT_LOG(RT_TAG_HLE) << "[opua] mouse camera: captured" << (captured ? "" : " (failed)") << std::endl;
    } else if (!want && captured) {
        SDL_SetWindowRelativeMouseMode(captured, false);
        captured = nullptr;
        if (g.trace) RT_LOG(RT_TAG_HLE) << "[opua] mouse camera: released" << std::endl;
    }
    kb.captured.store(captured != nullptr, std::memory_order_relaxed);
}
