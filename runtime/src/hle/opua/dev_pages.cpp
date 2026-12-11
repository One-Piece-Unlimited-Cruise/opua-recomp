// Cheats > General for OPUA (not in the game; the switches of the Unlimited Cruise recompilations' dev_pages, mapped
// onto RIPEAF's own state; vault entities/player-status). dev_menu.cpp shows the rows in the pause menu.
//   Infinite HP / Infinite SP  any lowering of the leader's HP / SP refused where the game writes it: the PlayStatus
//                     setters SetCurrent 80068f78 (whole units), SetCurrentFixed 800180e0 (20.12) and AddCurrent 8002c8a0
//                     (delta), plus the inlined SP drain CharaObj::StatusSpDrainUpdate 8002a944 (restored after).
//                     Leader = *(CharaManager *0x80449FD8 + 0x8C); HP record = *(*(leader + 0x30) + 0x14), SP = HP + 0x18
//                     (0x18-byte PlayStatus: +0 max, +4 current, 20.12 fixed point).
//   Always Break Shot  (OPUA's Break Rush) every listed command is the final one and the cooldown never runs, so each
//                     listed skill hit fires a Break Shot: before CharaBreakShot::Update 8016f9d0 for leader + 0x6B8
//                     (enabled +6): cooldown +0x10 = 0, remaining +0xC = 1, slot states +0x34[count +8] = 2 (final),
//                     last hit slot +0x58 = 9 (none).
//   No Knockdown       an attack that would knock the leader down staggers them instead: PlayObjParam::ApplyHitWork
//                     8006892c (hw, obj) clears the lift flag (hw +8 0x8000000) and the vertical velocity (+0x14) of a
//                     non-lethal knockdown hit, and PlayObjDamage::EnterFromHitWork 800aab9c (leader + 0x3C, hw) turns its
//                     kind (+0xC) into 1 (stagger) on the ground or 0xB (no reaction) in the air. Knockdown kinds: 3-10, and
//                     in the air also 1, 2, 13, 15, 20. A lethal hit (and ground kind 13, the KO) is left alone.
//   Freeze Enemies     enemies stop where they are: the EnemyManager stop byte *(0x8044A188) + 0xC58 that the game sets
//                     during a character change (EnemyObj::TaskUpdate 8008e614 skips AI and motion while it is set),
//                     written 1 every frame while on and 0 once when switched off. OPUA has no EnemyStop native.
#include "dev_pages.h"

#include "ai_view.h"
#include "hle_stubs.h"
#include "guest_call.h"
#include "guest_function_imports.h"
#include "memory.h"
#include "runtime_log.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace OpuaDev {

namespace {

using OpuaGuest::Call;
constexpr uint32_t kOn = 0xFFE25A, kOff = 0x9FB4C4;  // ON / OFF colours
constexpr uint32_t kCharaManagerPtr = 0x80449FD8, kEnemyManagerPtr = 0x8044A188;

bool g_infiniteHp = false, g_infiniteSp = false, g_alwaysBreakShot = false, g_noKnockdown = false, g_freeze = false;
bool g_wasFreeze = false;

bool GuestPtr(uint32_t p) { return (p >= 0x80000000u && p < 0x81800000u) || (p >= 0x90000000u && p < 0x94000000u); }
uint32_t Deref(uint32_t p) { return GuestPtr(p) ? Memory::Read32(p) : 0; }

// Test aid: OPUA_CHEATS=hp,sp,break,knockdown,freeze switches cheats on from the start.
void InitFromEnv() {
    static bool done = false;
    if (done) return;
    done = true;
    const char* v = std::getenv("OPUA_CHEATS");
    if (!v) return;
    const std::string s = v;
    g_infiniteHp = s.find("hp") != std::string::npos;
    g_infiniteSp = s.find("sp") != std::string::npos;
    g_alwaysBreakShot = s.find("break") != std::string::npos;
    g_noKnockdown = s.find("knockdown") != std::string::npos;
    g_freeze = s.find("freeze") != std::string::npos;
}

uint32_t Leader() { return Deref(Deref(kCharaManagerPtr) + 0x8C); }
// The leader's HP (0) or SP (1) PlayStatus record, or 0.
uint32_t LeaderStatus(int which) {
    const uint32_t arr = Deref(Deref(Leader() + 0x30) + 0x14);
    return GuestPtr(arr) ? arr + 0x18u * static_cast<uint32_t>(which) : 0;
}
bool Guarded(uint32_t st) {
    InitFromEnv();
    return st && ((g_infiniteHp && st == LeaderStatus(0)) || (g_infiniteSp && st == LeaderStatus(1)));
}
int32_t Current(uint32_t st) { return static_cast<int32_t>(Memory::Read32(st + 4)); }

Row OnOff(std::string label, std::string desc, bool on, std::function<void(const CpuContext&)> toggle) {
    Row r;
    r.label = std::move(label);
    r.desc = std::move(desc);
    r.value = on ? "ON" : "OFF";
    r.rgb = on ? kOn : kOff;
    r.toggle = std::move(toggle);
    return r;
}

std::vector<Row> GeneralRows(const CpuContext&) {
    InitFromEnv();
    std::vector<Row> rows;
    rows.push_back(OnOff("Infinite HP", "Your HP never goes down.", g_infiniteHp, [](const CpuContext&) { g_infiniteHp = !g_infiniteHp; }));
    rows.push_back(OnOff("Infinite SP", "Your SP never goes down.", g_infiniteSp, [](const CpuContext&) { g_infiniteSp = !g_infiniteSp; }));
    rows.push_back(OnOff("Always Break Shot", "Every listed attack finishes a Break Shot.", g_alwaysBreakShot,
                         [](const CpuContext&) { g_alwaysBreakShot = !g_alwaysBreakShot; }));
    rows.push_back(OnOff("No Knockdown", "Attacks never knock you down.", g_noKnockdown, [](const CpuContext&) { g_noKnockdown = !g_noKnockdown; }));
    rows.push_back(OnOff("Freeze Enemies", "Enemies stop where they are.", g_freeze, [](const CpuContext&) { g_freeze = !g_freeze; }));
    return rows;
}

// --- Cheats > Items -----------------------------------------------------------------------------------------------
// Every item of item/item_src.bin as the game holds it: the 0x100-byte records at *(ItemDataManage 0x803AD51C + 8)
// (= *(0x803AD524)), name at +0 (0x1A bytes), description at +0x1A, id copy at +0x83. Valid ids are 1 .. the first
// record whose +0x83 is not its id or whose name is empty (229 in RIPEAF; id 0 is "None"). A grants through
// GrantItemById 800186e4(CharaManager *0x80449FD8, id, n, showMessage 0, allowOverflow 1), the call the script
// native ItemGet 800a4f4c makes: the tool pallet (ItemEquip) first, then the bag (ItemBag), then the pallet again.
// ItemNum's count: 8003fa50(*(0x8044A048) + 0x10, id). The placeholder records (description "Reserve": 229,
// "Development Item": 195 "Theme 7", "Elimination Planned": 213, 214) are left out: 225 items. dev_menu.cpp shows the ids in the game's item grid (vault entities/items).
constexpr uint32_t kItemRecordsPtr = 0x803AD524, kItemRecordSize = 0x100, kGrantItemById = 0x800186E4,
                   kItemCount = 0x8003FA50, kItemSetPtr = 0x8044A048;

std::string ItemText(uint32_t at, uint32_t max) {
    std::string t;
    for (uint32_t i = 0; i < max; ++i) {
        const uint8_t ch = Memory::Read8(at + i);
        if (!ch) break;
        t.push_back(ch == 0x0A ? ' ' : static_cast<char>(ch));
    }
    // @sao@ (rod stats) and @size@ (catch size) are placeholders the game's item text fills in: dropped here.
    for (size_t a; (a = t.find('@')) != std::string::npos;) {
        const size_t b = t.find('@', a + 1);
        if (b == std::string::npos) break;
        t.erase(a, b - a + 1);
    }
    while (!t.empty() && t.front() == ' ') t.erase(t.begin());
    return t;
}

std::vector<uint32_t> ValidItems() {
    std::vector<uint32_t> ids;
    const uint32_t base = Deref(kItemRecordsPtr);
    if (!GuestPtr(base)) return ids;
    for (uint32_t id = 1; id < 256; ++id) {
        const uint32_t rec = base + id * kItemRecordSize;
        if (Memory::Read8(rec + 0x83) != id || !Memory::Read8(rec)) break;
        const std::string desc = ItemText(rec + 0x1A, 0x66);
        if (desc == "Reserve" || desc == "Development Item" || desc == "Elimination Planned") continue;  // placeholders
        ids.push_back(id);
    }
    return ids;
}

int ItemCount(const CpuContext& c, uint32_t id) {
    const uint32_t set = Deref(kItemSetPtr);
    return GuestPtr(set) ? static_cast<int>(Call(c, kItemCount, {set + 0x10, id})) : 0;
}

void GrantItem(const CpuContext& c, uint32_t id, int n) {
    const uint32_t cm = Deref(kCharaManagerPtr);
    if (!GuestPtr(cm)) return;
    const int before = ItemCount(c, id);
    const uint32_t ok = Call(c, kGrantItemById, {cm, id, static_cast<uint32_t>(n), 0, 1});
    const int after = ItemCount(c, id);
    RT_LOG(RT_TAG_HLE) << "[opua] cheats: item " << id << " \"" << ItemText(Deref(kItemRecordsPtr) + id * kItemRecordSize, 0x1A)
                       << "\" +" << n << ": count " << before << " -> " << after << (ok ? "" : " (no room for all)") << std::endl;
}

std::vector<Row> CheatsRows(const CpuContext&) {
    std::vector<Row> rows;
    Row general;
    general.label = "General";
    general.desc = "HP, SP, Break Shot, knockdowns and enemies.";
    general.open = [] {
        auto p = std::make_shared<Page>();
        p->title = "General";
        p->help = "A: switch";
        p->rows = GeneralRows;
        return p;
    };
    rows.push_back(general);
    Row items;
    items.label = "Items";
    items.desc = "Add any item to your bag.";
    items.grid = true;
    rows.push_back(items);
    return rows;
}

}  // namespace

std::vector<uint32_t> ValidItemIds() { return ValidItems(); }
void GrantItemById(const CpuContext& c, uint32_t id, int n) { GrantItem(c, id, n); }
int OwnedCount(const CpuContext& c, uint32_t id) { return ItemCount(c, id); }

std::shared_ptr<Page> CheatsPage() {
    auto p = std::make_shared<Page>();
    p->title = "Cheats";
    p->help = "A: open";
    p->rows = CheatsRows;
    return p;
}

// Debug: the Enemy AI view (ai_view.cpp), as the Unlimited Cruise recompilations' Debug > AI.
std::shared_ptr<Page> DebugPage() {
    auto p = std::make_shared<Page>();
    p->title = "Debug";
    p->help = "A: open";
    p->rows = [](const CpuContext&) {
        std::vector<Row> rows;
        Row r;
        r.label = "AI";
        r.desc = "Show what each enemy's AI sees and decides.";
        r.value = OpuaAiView::Get().view ? "ON" : "OFF";
        r.rgb = OpuaAiView::Get().view ? kOn : kOff;
        r.open = OpuaAiView::AiPage;
        rows.push_back(r);
        return rows;
    };
    return p;
}

bool InfiniteHp() { InitFromEnv(); return g_infiniteHp; }
bool InfiniteSp() { InitFromEnv(); return g_infiniteSp; }
bool AlwaysBreakShot() { InitFromEnv(); return g_alwaysBreakShot; }
bool NoKnockdown() { InitFromEnv(); return g_noKnockdown; }
bool FreezeEnemies() { InitFromEnv(); return g_freeze; }

void Tick() {
    InitFromEnv();
    const uint32_t em = Deref(kEnemyManagerPtr);
    if (!GuestPtr(em)) return;
    if (g_freeze) Memory::Write8(em + 0xC58, 1);
    else if (g_wasFreeze) Memory::Write8(em + 0xC58, 0);
    g_wasFreeze = g_freeze;
}

}  // namespace OpuaDev

// --- Infinite HP / SP: the PlayStatus setters -------------------------------------------------------------------------
extern "C" void OpuaDev_StatusSetCurrent(CpuContext* ctx) {  // (st, value in whole units, opt)
    const uint32_t st = ctx->gpr[3];
    if (OpuaDev::Guarded(st) && static_cast<int64_t>(static_cast<int32_t>(ctx->gpr[4])) * 4096 < OpuaDev::Current(st)) return;
    GuestFunctions::NextTranslation(0x80068F78)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x80068F78, OpuaDev_StatusSetCurrent, "OpuaDev_StatusSetCurrent");

extern "C" void OpuaDev_StatusSetCurrentFixed(CpuContext* ctx) {  // (st, value in 20.12, opt)
    const uint32_t st = ctx->gpr[3];
    if (OpuaDev::Guarded(st) && static_cast<int32_t>(ctx->gpr[4]) < OpuaDev::Current(st)) return;
    GuestFunctions::NextTranslation(0x800180E0)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x800180E0, OpuaDev_StatusSetCurrentFixed, "OpuaDev_StatusSetCurrentFixed");

extern "C" void OpuaDev_StatusAddCurrent(CpuContext* ctx) {  // (st, delta in whole units, opt)
    const uint32_t st = ctx->gpr[3];
    if (OpuaDev::Guarded(st) && static_cast<int32_t>(ctx->gpr[4]) < 0) return;
    GuestFunctions::NextTranslation(0x8002C8A0)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x8002C8A0, OpuaDev_StatusAddCurrent, "OpuaDev_StatusAddCurrent");

// The status-effect SP drain writes the record inline: put a lowered SP back.
extern "C" void OpuaDev_StatusSpDrain(CpuContext* ctx) {
    const uint32_t sp = OpuaDev::InfiniteSp() ? OpuaDev::LeaderStatus(1) : 0;
    const int32_t before = sp ? OpuaDev::Current(sp) : 0;
    GuestFunctions::NextTranslation(0x8002A944)(ctx);
    if (sp && OpuaDev::Current(sp) < before) Memory::Write32(sp + 4, static_cast<uint32_t>(before));
}
REGISTER_NATIVE_WRAPPER_AS(0x8002A944, OpuaDev_StatusSpDrain, "OpuaDev_StatusSpDrain");

// --- Test aid: OPUA_CHEATS_SELFTEST=<s> --------------------------------------------------------------------------------
// <s> seconds after the leader's first Break Shot update, and every 4 s after that (3 times), the leader takes a
// knockdown hit (kind 5, lift, 10 HP and 10 SP damage) through PlayObjParam::ApplyHitWork, as a hit receiver's tick
// delivers it, and loses 20 SP through PlayStatus::AddCurrent; the log shows HP / SP and the reaction kind before
// and after. With the switches off the hit lowers HP / SP and knocks the leader down; with them on it does not.
namespace {
int g_enemyTicks = 0, g_enemyStopped = 0;     // EnemyObj::TaskUpdate calls since the last self-test, and how many with the stop flag
int g_enterKindIn = -1, g_enterKindOut = -1;  // the leader's last EnterFromHitWork: hit kind as sent / as the game got it
void SelfTest(const CpuContext& c, uint32_t leader) {
    static const char* env = std::getenv("OPUA_CHEATS_SELFTEST");
    if (!env) return;
    static const double at = std::atof(env);
    static int frames = 0, done = 0;
    if (done >= 3 || ++frames < static_cast<int>((at + 4.0 * done) * 60.0)) return;
    ++done;
    const uint32_t hp = OpuaDev::LeaderStatus(0), sp = OpuaDev::LeaderStatus(1);
    if (!hp) return;
    const uint32_t hw = OpuaGuest::ScratchBelow(c, 0x40);
    for (uint32_t i = 0; i < 0x34; i += 4) Memory::Write32(hw + i, 0);
    Memory::Write8(hw + 0, 1);
    Memory::Write8(hw + 1, 1);
    Memory::Write16(hw + 4, 10);
    Memory::Write16(hw + 6, 10);
    Memory::Write32(hw + 8, 0x8000000);
    Memory::Write8(hw + 0xC, 5);
    const float vy = 6.f, one = 1.f;
    uint32_t b;
    std::memcpy(&b, &vy, 4); Memory::Write32(hw + 0x14, b);
    std::memcpy(&b, &one, 4); Memory::Write32(hw + 0x2C, b);
    const int32_t hp0 = OpuaDev::Current(hp), sp0 = OpuaDev::Current(sp);
    const uint32_t dmg = Memory::Read32(leader + 0x3C);
    const uint32_t st0 = OpuaDev::GuestPtr(dmg) ? Memory::Read32(dmg + 0x70) : 0;
    g_enterKindIn = g_enterKindOut = -1;
    OpuaGuest::Call(c, 0x8006892C, {hw, leader});
    if (OpuaDev::GuestPtr(dmg))
        RT_LOG(RT_TAG_HLE) << "[opua] cheats selftest " << done << ": PlayObjDamage on=" << Memory::Read32(dmg) << " EnterFromHitWork kind "
                           << g_enterKindIn << " -> " << g_enterKindOut << ", damage state +0x70 " << st0 << " -> " << Memory::Read32(dmg + 0x70) << std::endl;
    const int32_t hp1 = OpuaDev::Current(hp), sp1 = OpuaDev::Current(sp);
    OpuaGuest::Call(c, 0x8002C8A0, {sp, static_cast<uint32_t>(-20), 0});
    const int32_t sp2 = OpuaDev::Current(sp);
    RT_LOG(RT_TAG_HLE) << "[opua] cheats selftest " << done << ": switches hp=" << OpuaDev::InfiniteHp() << " sp=" << OpuaDev::InfiniteSp()
                       << " knockdown=" << OpuaDev::NoKnockdown() << " | knockdown hit: HP " << hp0 / 4096.0 << " -> " << hp1 / 4096.0
                       << ", SP " << sp0 / 4096.0 << " -> " << sp1 / 4096.0 << ", kind 5 -> " << static_cast<int>(Memory::Read8(hw + 0xC))
                       << ", lift " << ((Memory::Read32(hw + 8) & 0x8000000) ? 1 : 0) << " | AddCurrent(SP, -20): SP " << sp1 / 4096.0
                       << " -> " << sp2 / 4096.0 << std::endl;
    RT_LOG(RT_TAG_HLE) << "[opua] cheats selftest " << done << ": freeze switch=" << OpuaDev::FreezeEnemies() << " enemy ticks "
                       << g_enemyTicks << ", with stop flag 0x2000000 " << g_enemyStopped << std::endl;
    g_enemyTicks = g_enemyStopped = 0;
    const uint32_t bs = leader + 0x6B8;
    RT_LOG(RT_TAG_HLE) << "[opua] cheats selftest " << done << ": break shot switch=" << OpuaDev::AlwaysBreakShot() << " enabled="
                       << static_cast<int>(Memory::Read8(bs + 6)) << " count=" << Memory::Read32(bs + 8) << " remaining=" << Memory::Read32(bs + 0xC)
                       << " cooldown=" << Memory::Read32(bs + 0x10) << " state0=" << Memory::Read32(bs + 0x34) << " | enemy stop byte="
                       << static_cast<int>(OpuaDev::GuestPtr(OpuaDev::Deref(OpuaDev::kEnemyManagerPtr)) ? Memory::Read8(OpuaDev::Deref(OpuaDev::kEnemyManagerPtr) + 0xC58) : -1) << std::endl;
}
}  // namespace

// The self-test counts enemy updates and the ones EnemyObj::TaskUpdate 8008e614 left stopped (enemy +0x78 0x2000000);
// the Enemy AI view (ai_view.cpp) reads each enemy after its update.
extern "C" void OpuaDev_EnemyTaskUpdate(CpuContext* ctx) {
    static const bool on = std::getenv("OPUA_CHEATS_SELFTEST") != nullptr;
    const bool ai = OpuaAiView::Get().view || OpuaAiView::Trace();
    const uint32_t enemy = (on || ai) ? OpuaDev::Deref(OpuaDev::Deref(ctx->gpr[3]) + 0x10) : 0;  // enemy = *(*task + 0x10)
    const CpuContext c = *ctx;
    GuestFunctions::NextTranslation(0x8008E614)(ctx);
    if (on && OpuaDev::GuestPtr(enemy)) {
        ++g_enemyTicks;
        if (Memory::Read32(enemy + 0x78) & 0x2000000u) ++g_enemyStopped;
    }
    if (ai && OpuaDev::GuestPtr(enemy)) { try { OpuaAiView::OnEnemy(c, enemy); } catch (...) {} }
}
REGISTER_NATIVE_WRAPPER_AS(0x8008E614, OpuaDev_EnemyTaskUpdate, "OpuaDev_EnemyTaskUpdate");

// --- Always Break Shot ------------------------------------------------------------------------------------------------
extern "C" void OpuaDev_BreakShotUpdate(CpuContext* ctx) {
    const uint32_t bs = ctx->gpr[3];
    const uint32_t leader = OpuaDev::Leader();
    if (OpuaDev::GuestPtr(leader) && bs == leader + 0x6B8) { try { SelfTest(*ctx, leader); } catch (...) {} }
    if (OpuaDev::AlwaysBreakShot() && OpuaDev::GuestPtr(leader) && bs == leader + 0x6B8 && Memory::Read8(bs + 6)) {
        const uint32_t count = std::min<uint32_t>(Memory::Read32(bs + 8), 8);
        if (count > 0) {
            Memory::Write32(bs + 0x10, 0);   // cooldown
            Memory::Write32(bs + 0xC, 1);    // remaining: the next listed hit is the final one
            for (uint32_t i = 0; i < count; ++i) Memory::Write32(bs + 0x34 + 4 * i, 2);
            Memory::Write32(bs + 0x58, 9);   // no last hit slot
        }
    }
    GuestFunctions::NextTranslation(0x8016F9D0)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x8016F9D0, OpuaDev_BreakShotUpdate, "OpuaDev_BreakShotUpdate");

// --- No Knockdown -----------------------------------------------------------------------------------------------------
namespace {
bool IsKnockdownKind(uint32_t kind, bool air) {
    if (kind >= 3 && kind <= 10) return true;
    return air && (kind == 1 || kind == 2 || kind == 13 || kind == 15 || kind == 20);
}
bool Airborne(uint32_t obj) { const uint32_t f = OpuaDev::Deref(obj + 0x28); return OpuaDev::GuestPtr(f) && (Memory::Read32(f) & 2); }
bool Lethal(uint32_t hw) {
    if (OpuaDev::InfiniteHp()) return false;
    const uint32_t hp = OpuaDev::LeaderStatus(0);
    if (!hp) return false;
    const int32_t dmg = static_cast<int16_t>(Memory::Read16(hw + 4));
    uint32_t sb = Memory::Read32(hw + 0x2C);
    float scale;
    std::memcpy(&scale, &sb, 4);
    if (!(scale > 0)) scale = 1.f;
    return static_cast<double>(OpuaDev::Current(hp)) <= dmg * static_cast<double>(scale) * 4096.0;
}
bool g_inLeaderHit = false;
}  // namespace

extern "C" void OpuaDev_ApplyHitWork(CpuContext* ctx) {  // (hw, obj)
    const uint32_t hw = ctx->gpr[3], obj = ctx->gpr[4];
    const bool leaderHit = OpuaDev::NoKnockdown() && obj && obj == OpuaDev::Leader() && OpuaDev::GuestPtr(hw) && !Lethal(hw);
    if (leaderHit) {
        const uint32_t kind = Memory::Read8(hw + 0xC);
        const bool air = Airborne(obj);
        if (IsKnockdownKind(kind, air) && !(kind == 13 && !air)) {
            Memory::Write32(hw + 8, Memory::Read32(hw + 8) & ~0x8000000u);   // no lift
            Memory::Write32(hw + 0x14, 0);                                   // no vertical velocity
        }
    }
    g_inLeaderHit = leaderHit;
    GuestFunctions::NextTranslation(0x8006892C)(ctx);
    g_inLeaderHit = false;
}
REGISTER_NATIVE_WRAPPER_AS(0x8006892C, OpuaDev_ApplyHitWork, "OpuaDev_ApplyHitWork");

extern "C" void OpuaDev_EnterFromHitWork(CpuContext* ctx) {  // (damage = chara + 0x3C, hw)
    const uint32_t damage = ctx->gpr[3], hw = ctx->gpr[4];
    const uint32_t leader = OpuaDev::Leader();
    const bool leaderDamage = OpuaDev::GuestPtr(leader) && damage == Memory::Read32(leader + 0x3C) && OpuaDev::GuestPtr(hw);
    if (leaderDamage) g_enterKindIn = Memory::Read8(hw + 0xC);
    if (g_inLeaderHit && leaderDamage) {
        const uint32_t kind = Memory::Read8(hw + 0xC);
        const bool air = Airborne(leader);
        if (IsKnockdownKind(kind, air) && !(kind == 13 && !air)) Memory::Write8(hw + 0xC, air ? 0xB : 1);
    }
    if (leaderDamage) g_enterKindOut = Memory::Read8(hw + 0xC);
    GuestFunctions::NextTranslation(0x800AAB9C)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x800AAB9C, OpuaDev_EnterFromHitWork, "OpuaDev_EnterFromHitWork");
