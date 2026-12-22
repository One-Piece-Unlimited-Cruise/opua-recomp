// PC fishing controls for OPUA (ported from the Unlimited Cruise 2 recompilation's fishing_pc.cpp, itself the UC1 Play
// tab's play/fishing.js "Simple input"; not in the game). The game's fishing reads A and the remote's accelerometer
// through WiiMotion (vault entities/fishing); a keyboard / mouse player gets:
//   hold the cast key (left mouse, or any key that sends A) in the wind-up and a power bar swings 0 -> 1 -> 0; its
//   release plays a rod throw into the accelerometer with A held through it and let go in the follow-through, so the
//   game's own AnalyzeSwing power and cast speed formula decide the cast. The bar's top is set per rod so a full bar
//   lands 1.15 x the line length. A tap (under 8 frames) throws nothing. The hook key (right mouse, the shake key)
//   plays the 40 ms tip jerk; hold the cast key to reel; A / D lean, W raises the rod; Space (B) reels a line in, and
//   with the line in puts the rod away (D-pad Right).
// The PlayGuide pictures show these keys (tools/pcart_gen specs, guide kind; pc_pictures.cpp).
#include "fishing_pc.h"

#include "hle_stubs.h"
#include "abi_bridge.h"
#include "guest_call.h"
#include "guest_function_imports.h"
#include "memory.h"
#include "runtime_log.h"
#include "hle/opua/opua_hle_switch.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

#include "fishing_pc_opua.inc"  // the OPUA fishing object: update address, offsets, states (filled from Ghidra opua)

namespace OpuaFishing {
namespace {

bool GuestPtr(uint32_t p) { return (p >= 0x80000000u && p < 0x81800000u) || (p >= 0x90000000u && p < 0x94000000u); }
float F32(uint32_t at) { const uint32_t b = Memory::Read32(at); float f; std::memcpy(&f, &b, 4); return f; }

struct GameState {
    bool valid = false;
    int state = -1, step = -1;
    float linelen = 0;   // line length (m)
    float rodPower = 0;  // the rod's cast power
};

uint32_t g_fishing = 0;     // the fishing object whose update ran last
uint64_t g_updateFrame = 0; // the KPAD frame of that update
uint64_t g_frame = 0;       // KPAD frames

GameState ReadState() {
    GameState s;
    if (!GuestPtr(g_fishing) || g_frame - g_updateFrame > 2) return s;
    try {
        s.state = static_cast<int>(Memory::Read32(g_fishing + kOffState));
        s.step = static_cast<int>(Memory::Read32(g_fishing + kOffStep));
        s.linelen = F32(g_fishing + kOffLineLength);
        s.rodPower = RodCastPower(g_fishing);
        s.valid = true;
    } catch (...) {
        s.valid = false;
    }
    return s;
}

struct Ctl {
    MotionSource motion;
    bool prevPhys = true;
    int charge = 0, autoRelease = 0;
    bool waitRelease = false;
    double bar = 0;
    int lastState = -1, lastStep = -1;
    double effortTop = 1;
    float effortFor = -1;
    bool tilting = false;
    int rightFrames = 0, bFrames = 0;
    int autoHookWait = 0;  // frames before the auto-hook may jerk again
    bool trace = false, traceInit = false;
} g;

// The top effort: bisected so the top throw lands kSimpleOver x the line length with OPUA's fitted flight (.inc).
double EffortTop(float linelen, float rodPower) {
    const double target = linelen * kSimpleOver, dy = -1.5;
    auto dist = [&](double e) { (void)dy; const double v = CastSpeed(SimpleCastPower(e), rodPower); return v ? FlightDistanceOpua(v) : 0.0; };
    double lo = kEffortMin, hi = kEffortMax;
    if (dist(lo) >= target) hi = lo;
    else if (dist(hi) <= target) lo = hi;
    for (int k = 0; k < 24 && hi - lo > 1e-3; ++k) { const double m = (lo + hi) / 2; (dist(m) < target ? lo : hi) = m; }
    return hi;
}

}  // namespace

bool Active() {
    static const bool on = FISHING_PC_READY && OpuaHleEnabled("OPUA_HLE_FISHING_PC");
    return on && ReadState().valid;
}

bool Frame(const PadIn& in, int n, std::vector<V3>& samples, PadOut& out) {
    g_frame++;
    if (!g.traceInit) { g.traceInit = true; g.trace = std::getenv("OPUA_TRACE_FISHING") != nullptr; }
    out = PadOut{};
    const GameState s = Active() ? ReadState() : GameState{};
    if (!s.valid) {
        g.charge = 0; g.autoRelease = 0; g.waitRelease = false; g.lastState = -1;
        return false;
    }
    out.active = true;
    MotionSource& M = g.motion;
    if (s.linelen != g.effortFor && s.linelen > 0) { g.effortTop = EffortTop(s.linelen, s.rodPower); g.effortFor = s.linelen; }

    // The hook jerk (waiting for a bite / the fight).
    const bool phys = in.cast;
    if (in.hookEdge && !M.Playing() && IsHookState(s.state, s.step)) M.Play(RodJerk());
    // Test aid OPUA_FISHING_AUTOHOOK=1 (as in UC2): the same jerk as soon as a real bite dips the float (work +0x78
    // biting, +0x24 hook sub-step 0); once per bite, so the gesture is published before WiiMotion overwrites it.
    static const bool autoHook = std::getenv("OPUA_FISHING_AUTOHOOK") != nullptr;
    if (g.autoHookWait > 0) g.autoHookWait--;
    if (autoHook && s.state == 3 && !M.Playing() && !g.autoHookWait && Memory::Read8(g_fishing + 0x78) && Memory::Read32(g_fishing + 0x24) == 0) {
        M.Play(RodJerk());
        g.autoHookWait = 40;
        if (g.trace) RT_LOG(RT_TAG_HLE) << "[opua] fishing auto-hook" << std::endl;
    }
    // The tilt: the move keys (A / D lean, W raise).
    const float lx = std::clamp(in.sx, -1.f, 1.f), py = std::max(in.sy, 0.f);
    const bool pushed = std::fabs(lx) > 0.1f || py > 0.1f;
    if (!M.Playing() && (pushed || g.tilting)) { M.Set(TiltAccelOpua(py, lx)); g.tilting = pushed; }

    bool A = phys;
    if (s.state != g.lastState || s.step != g.lastStep) {
        if (IsWindUp(s.state, s.step)) { g.charge = 0; g.bar = 0; }
        if (g.trace) RT_LOG(RT_TAG_HLE) << "[opua] fishing state " << s.state << " step " << s.step << " line " << s.linelen
                                        << " rod power " << s.rodPower << " (rod field 0x" << std::hex << Memory::Read32(g_fishing + 0x80) << ", line field 0x" << Memory::Read32(g_fishing + 0x84) << std::dec << ")" << std::endl;
        g.lastState = s.state; g.lastStep = s.step;
    }
    if (IsWindUp(s.state, s.step) && !g.autoRelease && !g.waitRelease) {
        if (phys) { g.charge++; g.bar = PingPong(static_cast<double>(g.charge) / kChargeFrames); }
        else if (g.prevPhys && g.charge >= kMinCharge) {
            const Throw t = SimpleThrow(g.bar * g.effortTop);
            M.Play(ThrowTimeline(t));
            g.autoRelease = ThrowFrames(t);
            A = true;
            if (g.trace) RT_LOG(RT_TAG_HLE) << "[opua] fishing throw bar " << g.bar << " effort " << g.bar * g.effortTop
                                            << " g " << t.g << " ms " << t.ms << std::endl;
        }
    }
    g.prevPhys = phys;
    if (g.autoRelease > 0) { A = true; if (--g.autoRelease == 0) { A = false; g.waitRelease = true; } }
    else if (g.waitRelease) { if (!phys) g.waitRelease = false; A = false; }
    out.A = A;

    // Space / Backspace: with the line out B reels it in; with the line in (not throwing) D-pad Right puts the rod away.
    // B is one frame and only while the line is out: a B that reaches state 0 is the field jump, which drops the rod.
    if (in.quitEdge) {
        if (IsLineIn(s.state, s.step)) g.rightFrames = 3;
        else g.bFrames = 1;
    }
    if (IsLineIn(s.state, s.step)) g.bFrames = 0;
    if (g.rightFrames > 0) { out.right = PutAwayIsDpadRight; g.rightFrames--; }
    if (g.bFrames > 0) { out.B = true; g.bFrames--; }

    M.Frame(n, samples);
    return true;
}

}  // namespace OpuaFishing

#if FISHING_PC_READY
// The fishing update: caches the fishing object (r3) and the frame it ran in, which Active() / Frame() read.
// OPUA_TRACE_FISHING also logs the lure flight (state 1) each frame: the cast speed (+0xB0, f32) and
// CharaFishing::GetLureDistance(work, chara, 0) 80054168 (f1), to fit the Simple bar to OPUA's flight.
static double CallF(const CpuContext& caller, uint32_t address, std::initializer_list<uint32_t> args) {
    CpuContext c = OpuaGuest::MakeCallContext(caller);
    uint32_t r = 3;
    for (uint32_t a : args) c.gpr[r++] = a;
    CpuContextScope scope(&c);
    InvokeIndirectCpu(address, &c);
    return c.fpr[1].d;
}
extern "C" void OpuaFishing_Update(CpuContext* ctx) {
    const uint32_t work = ctx->gpr[3], chara = ctx->gpr[4];
    const CpuContext caller = *ctx;
    OpuaFishing::g_fishing = work;
    OpuaFishing::g_updateFrame = OpuaFishing::g_frame;
    GuestFunctions::NextTranslation(kFishingUpdate)(ctx);
    static const bool trace = std::getenv("OPUA_TRACE_FISHING") != nullptr;
    if (!trace || !OpuaFishing::GuestPtr(work)) return;
    try {
        static int lastState = -1;
        const int state = static_cast<int>(Memory::Read32(work + kOffState));
        if (state == 1 || (lastState == 1 && state != 1)) {
            const double d = CallF(caller, MKW_GADDR(80054168), {work, chara, 0});
            RT_LOG(RT_TAG_HLE) << "[opua] fishing flight state " << state << " speed " << OpuaFishing::F32(work + 0xB0)
                               << " distance " << d << std::endl;
        }
        lastState = state;
    } catch (...) {}
}
REGISTER_NATIVE_WRAPPER_AS(0x800519D4, OpuaFishing_Update, "OpuaFishing_Update");

// Test aid (OPUA_FISHING_GRANT_ROD=1, off by default): the first time CharaAction::ToolSelectCheck(chara) 80020f3c runs,
// tool slot 0 of the current tool set gets the Fishing Rod (item 7), so D-pad Up (keyboard: arrow up) equips it and
// fishing starts from a new game. The tool pallet is *(chara + 0x72C): +0 set count, +8 the item container, whose +8
// points to its 16-byte entries {u32 item id, u8 present at +4, u32 +8, u32 +0xC: the 8003d1e8 params, item 7's rod /
// line rows}, index set * 3 + slot (8005477c -> 8003ed40); the current set from 800547ec (pallet). Item 7's known bit (2 bits an id at *(0x8044A048) + 0x28 + id / 4)
// lets fishing points count. ^[inferred layout: Ghidra opua 80020f3c, 80028890, 8003ed40]
// OPUA_TEST_TOOL_ITEM=<id> (off by default) puts that item in slot 0 instead, e.g. 2 = Pickaxe, 4 = Bug-Catcher Net
// (items.md; the tool swing test of wiimote_opua.cpp).
extern "C" void OpuaFishing_ToolSelectCheck(CpuContext* ctx) {
    static bool done = false;
    // OPUA_TRACE_FISHING: the leader's position (CharaObj::GetPosition: posture *(*(*(chara + 4)) + 0x58) + 0x10) every
    // 5 s, to place a test at a fishing region.
    static int posTick = 0;
    if (std::getenv("OPUA_TRACE_FISHING") && (posTick++ % 300) == 0 && OpuaFishing::GuestPtr(ctx->gpr[3])) {
        try {
            const uint32_t n = Memory::Read32(ctx->gpr[3] + 4), h = OpuaFishing::GuestPtr(n) ? Memory::Read32(n) : 0;
            const uint32_t post = OpuaFishing::GuestPtr(h) ? Memory::Read32(h + 0x58) : 0;
            if (OpuaFishing::GuestPtr(post))
                RT_LOG(RT_TAG_HLE) << "[opua] fishing: leader at " << OpuaFishing::F32(post + 0x10) << ", " << OpuaFishing::F32(post + 0x14) << ", " << OpuaFishing::F32(post + 0x18) << std::endl;
        } catch (...) {}
    }
    static const uint32_t grantId = [] {
        if (const char* t = std::getenv("OPUA_TEST_TOOL_ITEM")) return static_cast<uint32_t>(std::strtoul(t, nullptr, 0));
        return std::getenv("OPUA_FISHING_GRANT_ROD") ? 7u : 0u;
    }();
    const bool grant = grantId != 0;
    const uint32_t chara = ctx->gpr[3];
    if (grant && !done && OpuaFishing::GuestPtr(chara)) {
        try {
            const uint32_t pallet = Memory::Read32(chara + 0x72C);
            const uint32_t box = OpuaFishing::GuestPtr(pallet) ? Memory::Read32(pallet + 8) : 0;  // the item container
            const uint32_t items = OpuaFishing::GuestPtr(box) ? Memory::Read32(box + 8) : 0;      // its entries (8003ed40)
            if (OpuaFishing::GuestPtr(items)) {
                const CpuContext c = *ctx;
                const uint32_t set = OpuaGuest::Call(c, MKW_GADDR(800547EC), {pallet});
                const uint32_t e = items + (set * 3) * 16;
                Memory::Write32(e, grantId);
                Memory::Write8(e + 4, 1);
                Memory::Write32(e + 8, 0);
                Memory::Write32(e + 0xC, 0);
                if (Memory::Read32(pallet) < 1) Memory::Write32(pallet, 1);
                const uint32_t known = Memory::Read32(MKW_GADDR(8044A048));
                if (OpuaFishing::GuestPtr(known))
                    Memory::Write8(known + 0x28 + grantId / 4, Memory::Read8(known + 0x28 + grantId / 4) | (1u << ((grantId % 4) * 2)));
                done = true;
                RT_LOG(RT_TAG_HLE) << "[opua] test tool (item " << grantId << ") put in tool set " << set << " slot 0" << std::endl;
            }
        } catch (...) {}
    }
    GuestFunctions::NextTranslation(MKW_GADDR(80020F3C))(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x80020F3C, OpuaFishing_ToolSelectCheck, "OpuaFishing_ToolSelectCheck");
#endif
