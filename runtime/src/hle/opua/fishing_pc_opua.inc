// The OPUA fishing object as fishing_pc.cpp reads it (Ghidra opua 2026-12-09; vault entities/fishing).
// CharaFishing::Update(work, chara) 800519d4 runs every frame while the rod is equipped (ItemUse action 0x12 ->
// CharaFishing::ItemUseUpdate 800545d4); work (r3) is the 0x143C-byte CharaFishing:
//   +0x14 state, +0x1C step, +0x24 hook sub-step (0 idle), +0x48 the rod's line length (state 1 -> 2 past it),
//   +0x78 biting now, +0x80 rod row (+4 cast power, f32).
// States: 0 rod out (steps 0 init, 1 pose, 2 idle: an A trig starts the wind-up, 3 wind-up with A held: the cast is
// decided on the A release frame by AnalyzeSwing over the 60-sample acc_value ring, 4 throw), 1 lure flight, 2 line
// too long, 3 waiting for a bite, 4 fight, 5 fish lost / line broke, 6 an item hooked, 7 catch result, 8 landed off water.
// The hook: any WiiMotion gesture (+0x1320 != 0) in states 3 / 4 / 6 with +0x24 == 0. B (trig 0x8000) reels a line
// in only while it is out; D-pad Right (CharaAction::ToolSelectCheck 80020f3c) puts the rod away.
#define FISHING_PC_READY 1
#define FISHING_UPDATE_ADDR MKW_GADDR(800519D4)
const uint32_t kFishingUpdate = FISHING_UPDATE_ADDR;
constexpr uint32_t kOffState = 0x14, kOffStep = 0x1C, kOffLineLength = 0x48;
inline float RodCastPower(uint32_t work) {
    const uint32_t row = Memory::Read32(work + 0x80);
    if (!((row >= 0x80000000u && row < 0x81800000u) || (row >= 0x90000000u && row < 0x94000000u))) return 10.f;
    const uint32_t b = Memory::Read32(row + 4);
    float f;
    std::memcpy(&f, &b, 4);
    return f;
}
inline bool IsWindUp(int state, int step) { return state == 0 && step == 3; }
inline bool IsHookState(int state, int) { return state == 3 || state == 4 || state == 6; }
inline bool IsLineIn(int state, int step) { return state == 0 && step != 4; }
constexpr bool PutAwayIsDpadRight = true;

// The tilt as OPUA reads it (WiiMotion_GetTilt 8004ac98, the mean of about the last 15 samples): raise =
// y <= 0 ? clamp((z + 0.4) / -0.68, 0, 1) : 1; lean = sign(-10x) * clamp(|10x| - 2.5, 0, 1). UC2's TiltAccel (full
// lean at |x| 0.3, full raise at z -1) gives only half a lean and 0.88 of a raise here, so the remote is held at
// x = -(0.25 + 0.1 * |lean|) * sign(lean) and z = -(0.4 + 0.68 * pitch), y below 0.
inline OpuaFishing::V3 TiltAccelOpua(float pitch, float lean) {
    const float p = std::clamp(pitch, 0.f, 1.f), l = std::clamp(lean, -1.f, 1.f);
    const float x = l == 0 ? 0.f : -(0.25f + 0.1f * std::fabs(l)) * (l > 0 ? 1.f : -1.f);
    const float z = p > 0 ? -(0.4f + 0.68f * p) : 0.f;
    const float y = -std::sqrt(std::max(0.05f, 1.f - x * x - z * z));
    return {x, y, z};
}

// The lure flight, fitted in the recompilation (OPUA_TRACE_FISHING, Plains to Adventure on land, Fishing Rod: cast
// power 10, line 15): cast speeds 11.39 / 15.87 landed at 9.96 / 14.44 (lure-to-player, CharaFishing::GetLureDistance
// 80054168); 19.80 and 28.04 passed the 15 line (state 2). The UC2 flight model (gravity 49) predicts a third of that.
// ^[inferred: two landings on sloping ground; not fitted over water]
inline double FlightDistanceOpua(double speed) { return std::max(0.0, speed - 1.43); }
