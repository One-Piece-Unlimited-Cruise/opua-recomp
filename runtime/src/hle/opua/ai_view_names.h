// Names for OPUA's Enemy AI view (vault entities/enemy-ai). The game stores no AI names: the ids, cond addresses and
// events were read in Ghidra project opua; the state names are inferred from what each state's enter / update
// function does (only states 1-8, 13, 14, 17, 22 and 38 are read), the cond names from what each cond tests.
#pragma once

#include <cstdint>
#include <cstdio>

namespace OpuaAiView {

inline const char* MobStateName(int s) {
    switch (s) {
        case 0: return "None";
        case 1: return "Stand";
        case 2: return "Approach";
        case 3: return "Turn";
        case 4: return "Orbit";
        case 5: return "Wait";
        case 6: return "Move";
        case 7: return "Attack";
        case 8: return "Attack2";
        case 13: return "KO";
        case 14: return "Die";
        case 17: return "KO2";
        case 22: return "ChaseRoll";
        case 38: return "LeaveZone";
        default: break;
    }
    static char b[8][8];
    static int k = 0;
    char* out = b[k++ & 7];
    std::snprintf(out, 8, "S%d", s);
    return out;
}

// Colours by kind: grey idle, orange closing in, red attack, blue down, light other.
inline uint32_t MobStateRgb(int s) {
    switch (s) {
        case 1: case 5: return 0x9FB4C4;
        case 2: case 3: case 4: case 6: case 22: return 0xFF9A3C;
        case 7: case 8: return 0xFF4A4A;
        case 13: case 14: case 17: return 0x6AB0FF;
        case 38: return 0xC080FF;
        default: return 0xDDDDDD;
    }
}

// The transition conds (EnemyManager::BuildTransitionLists 8008699C, read in EnemyTransList::EvaluateNode 80095398):
// each returns an event id that EnemyStateMap 803531C8 turns into the next state. Canonical (NTSC-U) addresses, mapped
// to the running release when they are compared.
struct CondName { uint32_t addr; const char* name; };
constexpr CondName kCondNames[] = {
    {0x80087274, "NotAtKeepDist"},  {0x8008728C, "AtKeepDist"},     {0x800872A4, "CooledAndNotice"},
    {0x800872D0, "EvNotice"},       {0x800872E8, "RangeOrMove"},    {0x8008EBF0, "TimerRangeOrMove"},
    {0x80087300, "Timer0"},         {0x80087318, "InRadius18"},     {0x80087330, "Ev02000000"},
    {0x80087348, "InAttackRange"},  {0x80087360, "Ev10000000"},     {0x80087378, "Ev04000000"},
    {0x80087390, "Ev08000000"},     {0x800873A8, "GroupInR20"},     {0x800873D4, "NoNotice"},
    {0x800873EC, "Flag40000000"},   {0x80087404, "Ev00800000"},     {0x8008741C, "Ev01000000"},
    {0x8008EAE8, "AttackRoll"},     {0x8008EC2C, "NearRoll"},       {0x8008ED24, "TimerPickMove"},
    {0x8008EDF4, "Cond8008EDF4"},   {0x8008EE40, "Cond8008EE40"},   {0x8008EE7C, "Contact"},
    {0x8008EEA8, "Cond8008EEA8"},   {0x8008EED4, "Airborne"},       {0x8008EF34, "Cond8008EF34"},
    {0x8008EF5C, "Ev00040000"},     {0x8008EF74, "Ev00020000"},     {0x8008EF8C, "FarFromTarget"},
    {0x8008EFE4, "Cond8008EFE4"},   {0x8008F040, "OutOfZone"},      {0x8008F068, "AtHome"},
    {0x8008F0D0, "ChaseRingRoll"},
};

inline const char* CondName(uint32_t addr) {
    for (const auto& c : kCondNames)
        if (GuestRegion::TryMap(c.addr) == addr) return c.name;
    static char b[4][16];
    static int k = 0;
    char* out = b[k++ & 3];
    std::snprintf(out, 16, "%08X", addr);
    return out;
}

// Perception bits (EnemyObj::UpdatePerception 8008BD44 writes +0x90; the last frame's copy is at +0xB8). r = the
// body radius, P = the AI parameter row.
struct BitName { uint32_t bit; const char* name; };
constexpr BitName kPerceptionBits[] = {
    {0x80000000, "contact"},      {0x40000000, "notice"},        {0x10000000, "facing+range"},
    {0x08000000, "atk0"},         {0x04000000, "atk1"},          {0x02000000, "atk2"},
    {0x01000000, "keep dist"},    {0x00800000, "you face it"},   {0x00400000, "behind it"},
    {0x00200000, "r18"},          {0x00100000, "r1C"},           {0x00080000, "group out"},
    {0x00040000, "chase ring"},
};

}  // namespace OpuaAiView
