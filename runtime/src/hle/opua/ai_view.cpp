// Enemy AI view for OPUA. See ai_view.h. Facts used here, all read in Ghidra project opua (vault entities/enemy-ai):
//   Mobs     EnemyObj::TaskUpdate 8008E614 runs once per live enemy per frame (enemy = *(*task + 0x10)); the wrapper
//            in dev_pages.cpp calls OnEnemy after it. EnemyObj (0x270): +0x5C size class (body radius = size row
//            mgr + 0x7C + cls * 0x14, +0), +0x64 enemy id, +0x68 AI type, +0x6C state, +0x78 flags, +0x7C state timer
//            (ms), +0x8C last frame's events, +0xB8 last frame's perception bits, +0x104 distance to the target,
//            +0x178 home, +0x1E0 attack kind, +0x1FC cooldown, +0x21C target node, +0x234 zone. Position as
//            CharaObj::GetPosition 8000A720: *(*(*(chara + 4)) + 0x58) + 0x10. Yaw: CharaObj::GetEuler 80009C38
//            returns the euler, +4 = yaw in 16-bit BAM, atan2(x, z) (8002D8DC, as EnemyObj::IsFacingTarget 800944A8
//            compares it).
//   AI rows  EnemyManager::GetAIParam 80089154: mgr + 0x1D0 + type * 0x70 (19 types): +0xC notice, +0x14 keep
//            distance, +0x18 / +0x1C radii, +0x30 / +0x34 / +0x38 attack range by kind, +0x3C / +0x40 / +0x44 chance
//            (%, 0 = 100), +0x60 / +0x64 chase ring, +0x68 chase chance (EnemyObj::UpdatePerception 8008BD44 adds the
//            body radius to each range).
//   States   EnemyObj::RunTransitions 8008D090 -> EnemyTransList::Evaluate 80095528 -> EvaluateNode 80095398(node, e):
//            node {next, prev, cond, action}; cond(e) returns an event, action = EnemyObj::MapEventToState
//            8008D020(e, event) returns the state (EnemyStateMap 803531C8). EnemyObj::ChangeState 8008D1D4(e, state).
//            Lists *(mgr + 0xC00 / 0xC04 / 0xC08 / 0xC0C / 0xC10), heads {first, last} at list + state * 8 (0..0x29,
//            0x2A any state). RandMT::NextU32 8025AB84: a roll inside a cond is 100 * u / 2^32.
//   Zones    EnemyManager::UpdateSpawnZones 800887B8 once per field frame (the frame hook): zone list
//            *(803AE990 + area * 8), area = EnemyManager::GetZoneArea 80089D8C (< 0x17); zone (0x134) +0 next, +8 centre,
//            +0x18 / +0x1C / +0x20 (encount) / +0x24 radii, +0xF0 active; player distance is horizontal.
//   Planner  CharaAI::Update 8012C914 (CharaAICtrl::Update 800122E4 calls it for chara + 0x9C's CharaAI): CharaAI +0 AiFsm
//            (+4 current behaviour id, AiFsm::GetCurrent 8012ED4C), +4 behaviour group, +8 global group (+0x10 first
//            node, nodes linked at +4, node +0x14 behaviour id: AiNode::GetBehaviourId 8012EEF0), +0x14 owner, +0x18
//            target, +0x28 has target, +0x3C distance, +0x50 yaw delta (BAM, CharaAI::UpdateContext 8012DE14), +0x5C
//            best score, +0x60 best node (CharaAI::SelectBestNode 8012E0E0).
//   Camera   BattleCamera *(0x80449FA8) +0x30 handle -> ALCameraGC (ALCameraGC::UpdateMatrices 8027B474): +0xFC view
//            Mtx34, +0xBC projection Mtx44. The overlay projects world points with them onto the window (the picture
//            is stretched to the window).
#include "ai_view.h"

#include "ai_view_font.h"
#include "ai_view_names.h"
#include "abi_bridge.h"
#include "game_text.h"
#include "guest_call.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"
#include "runtime_log.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

extern "C" int g_gxFrameCount;  // hle/gx/gx_copy.cpp, counted per GXCopyDisp

namespace OpuaAiView {
namespace {

const uint32_t kEnemyManagerPtr = MKW_GADDR(8044A188), kCharaManagerPtr = MKW_GADDR(80449FD8), kBattleCameraPtr = MKW_GADDR(80449FA8);
const uint32_t kZoneLists = MKW_GADDR(803AE990);
const uint32_t kGetZoneArea = MKW_GADDR(80089D8C), kGetEuler = MKW_GADDR(80009C38);
constexpr uint32_t kOn = 0xFFE25A, kOff = 0x9FB4C4;
constexpr float kPi = 3.14159265f;

bool GuestPtr(uint32_t p) { return (p >= 0x80000000u && p < 0x81800000u) || (p >= 0x90000000u && p < 0x94000000u); }
uint32_t Deref(uint32_t p) { return GuestPtr(p) ? Memory::Read32(p) : 0; }
float F32(uint32_t at) { return Memory::ReadFloat32(at); }
int32_t S32(uint32_t at) { return static_cast<int32_t>(Memory::Read32(at)); }

Settings g_settings;
std::mutex g_mutex;  // everything below (game thread writes, overlay reads)
uint32_t g_frame = 0;

}  // namespace

Settings& Get() { return g_settings; }

bool Trace() {
    static const bool on = [] {
        const char* v = std::getenv("OPUA_TRACE_AI");
        return v && *v && *v != '0';
    }();
    return on;
}

namespace {

struct AiRow {
    bool ok = false;
    float notice = 0, keep = 0, r18 = 0, r1c = 0, atk[3] = {}, chance[3] = {}, chaseMin = 0, chaseMax = 0, chaseChance = 0;
};

struct Mob {
    uint32_t addr = 0, zone = 0, target = 0;
    int enemyId = -1, aiType = -1, state = -1, attackKind = -1;
    uint32_t flags = 0, events = 0, perception = 0;
    int32_t timer = 0, cooldown = 0;
    float pos[3] = {}, home[3] = {}, targetPos[3] = {}, dist = 0, radius = 0, yaw = 0;
    float hp = -1, hpMax = -1;
    AiRow row;
    uint32_t stateSince = 0;
};

struct Zone {
    uint32_t addr = 0;
    float center[3] = {}, r[4] = {}, dist = 0;
    bool active = false;
};

struct Event {
    uint32_t frame, who;
    std::string text;
    int count = 1;
};

struct CondResult {
    uint32_t frame = 0, state = 0;  // state = what the node returned (0 = no)
    float roll = -1;
};

struct Planner {
    uint32_t ai = 0, owner = 0, target = 0, bestNode = 0, frame = 0;
    uint32_t running = 0, bestBeh = 0;  // behaviour objects: AiFsm +4, the best node's +0x14
    bool hasTarget = false;
    float dist = 0, yawDeg = 0, bestScore = 0, pos[3] = {}, targetPos[3] = {}, hp = -1, hpMax = -1;
    // Per node: the node, its behaviour object (node +0x14), the behaviour id (object +0x18), the weight (node +0x18)
    // and the attack slot (node +0x1C, for the attack behaviours 0x80-0xF0).
    struct Node { uint32_t node, beh, id; float weight; int slot; };
    std::vector<Node> nodes[2];  // global, behaviour
    std::map<uint32_t, uint32_t> ids;  // behaviour object -> id
    std::string Name(uint32_t beh) const {
        const auto it = ids.find(beh);
        if (it == ids.end()) { char b[12]; std::snprintf(b, sizeof(b), "%X", beh); return b; }
        return IdName(it->second);
    }
    static std::string IdName(uint32_t id) {
        char b[24];
        if (id >= 0x80 && id <= 0xF0 && (id & 0xF) == 0) std::snprintf(b, sizeof(b), "atk%u", (id - 0x80) >> 4);
        else std::snprintf(b, sizeof(b), "0x%X", id);
        return b;
    }
};

struct Camera {
    bool ok = false;
    float view[12] = {}, proj[16] = {};
};

std::vector<Mob> g_pending;  // this frame's enemies, as their updates run
std::vector<Mob> g_mobs;     // the last complete frame
std::vector<Zone> g_zones;
std::map<uint32_t, Mob> g_last;
std::deque<Event> g_log;
std::map<uint32_t, std::deque<std::pair<uint32_t, int>>> g_history;
std::map<uint32_t, std::map<uint32_t, CondResult>> g_conds;  // enemy -> cond -> last result
std::map<uint32_t, Planner> g_planners;
Camera g_camera;
float g_playerPos[3] = {};
uint32_t g_snapGx = 0;  // g_gxFrameCount at the last frame hook

// The cond running (EvaluateNode), for the RandMT wrapper; the last fired cond / event per enemy, for ChangeState.
uint32_t g_condEnemy = 0, g_condFn = 0;
float g_condRoll = -1;
struct Fired { uint32_t frame = 0, cond = 0, event = 0; float roll = -1; };
std::map<uint32_t, Fired> g_fired;
int g_lastEvent = 0;

void PushEvent(uint32_t who, std::string text) {
    if (Trace()) RT_LOG(RT_TAG_HLE) << "[opua] ai: " << std::hex << who << std::dec << " " << text << std::endl;
    for (auto it = g_log.rbegin(); it != g_log.rend() && g_frame - it->frame < 600; ++it)
        if (it->who == who) {
            if (it->text == text) { ++it->count; it->frame = g_frame; return; }
            break;
        }
    g_log.push_back({g_frame, who, std::move(text)});
    while (g_log.size() > 200) g_log.pop_front();
}

void ReadPos(uint32_t chara, float* out) {
    const uint32_t post = Deref(Deref(Deref(chara + 4)) + 0x58);
    if (!GuestPtr(post)) return;
    for (int k = 0; k < 3; ++k) out[k] = F32(post + 0x10 + 4 * k);
}

// HP of a PlayObj: status array *(*(obj + 0x30) + 0x14), record 0 {+0 max, +4 current, 20.12} (vault entities/player-status).
void ReadHp(uint32_t obj, float& cur, float& mx) {
    const uint32_t st = Deref(Deref(obj + 0x30) + 0x14);
    if (!GuestPtr(st)) return;
    mx = S32(st) / 4096.f;
    cur = S32(st + 4) / 4096.f;
}

AiRow ReadAiRow(uint32_t mgr, int type) {
    AiRow r;
    if (!GuestPtr(mgr) || type < 0 || type >= 19) return r;
    const uint32_t a = mgr + 0x1D0 + static_cast<uint32_t>(type) * 0x70;
    r.ok = true;
    r.notice = F32(a + 0xC);
    r.keep = F32(a + 0x14);
    r.r18 = F32(a + 0x18);
    r.r1c = F32(a + 0x1C);
    for (int k = 0; k < 3; ++k) { r.atk[k] = F32(a + 0x30 + 4 * k); r.chance[k] = F32(a + 0x3C + 4 * k); }
    r.chaseMin = F32(a + 0x60);
    r.chaseMax = F32(a + 0x64);
    r.chaseChance = F32(a + 0x68);
    return r;
}

std::string Hex(uint32_t v) { char b[12]; std::snprintf(b, sizeof(b), "%X", v); return b; }

// Once per field frame: the enemies the last frame's updates saw become the snapshot; zones, player, camera.
void FrameHook(const CpuContext& c) {
    if (!g_settings.view && !Trace()) {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_pending.clear();
        return;
    }
    const uint32_t mgr = Deref(kEnemyManagerPtr);
    const uint32_t leader = Deref(Deref(kCharaManagerPtr) + 0x8C);
    float player[3] = {};
    if (GuestPtr(leader)) ReadPos(leader, player);
    std::vector<Zone> zones;
    if (GuestPtr(mgr)) {
        const int area = static_cast<int>(OpuaGuest::Call(c, kGetZoneArea, {}));
        if (Trace() && g_frame % 300 == 0) {
            std::string counts;
            for (uint32_t a = 0; a < 0x18; ++a) {
                int n = 0;
                for (uint32_t z = Memory::Read32(kZoneLists + a * 8); GuestPtr(z) && n < 999; z = Memory::Read32(z)) ++n;
                counts += " " + std::to_string(n);
            }
            RT_LOG(RT_TAG_HLE) << "[opua] ai: area " << area << ", zones per area:" << counts << ", groups list 0x"
                               << std::hex << Deref(Deref(mgr + 0x74) + 8) << std::dec << std::endl;
        }
        if (area >= 0 && area < 0x17) {
            int guard = 0;
            for (uint32_t z = Memory::Read32(kZoneLists + area * 8); GuestPtr(z) && guard < 128; z = Memory::Read32(z), ++guard) {
                Zone zn;
                zn.addr = z;
                for (int k = 0; k < 3; ++k) zn.center[k] = F32(z + 8 + 4 * k);
                for (int k = 0; k < 4; ++k) zn.r[k] = F32(z + 0x18 + 4 * k);
                zn.active = Memory::Read8(z + 0xF0) != 0;
                const float dx = zn.center[0] - player[0], dz = zn.center[2] - player[2];
                zn.dist = std::sqrt(dx * dx + dz * dz);
                zones.push_back(zn);
            }
        }
    }
    Camera cam;
    const uint32_t gc = Deref(Deref(Deref(kBattleCameraPtr) + 0x30));
    if (GuestPtr(gc)) {
        for (int k = 0; k < 12; ++k) cam.view[k] = F32(gc + 0xFC + 4 * k);
        for (int k = 0; k < 16; ++k) cam.proj[k] = F32(gc + 0xBC + 4 * k);
        cam.ok = std::fabs(cam.proj[14] + 1.f) < 1e-3f;  // a GX perspective matrix: row 3 = (0, 0, -1, 0)
        static bool logged = false;
        if (Trace() && !logged) {
            logged = true;
            RT_LOG(RT_TAG_HLE) << "[opua] ai: camera 0x" << std::hex << gc << std::dec << " proj " << cam.proj[0] << " " << cam.proj[5]
                               << " " << cam.proj[10] << " " << cam.proj[11] << " " << cam.proj[14] << " view row0 " << cam.view[0]
                               << " " << cam.view[1] << " " << cam.view[2] << " " << cam.view[3] << (cam.ok ? " (perspective)" : " (not used)") << std::endl;
        }
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    ++g_frame;
    g_snapGx = static_cast<uint32_t>(g_gxFrameCount);
    for (int k = 0; k < 3; ++k) g_playerPos[k] = player[k];
    g_zones = std::move(zones);
    g_camera = cam;
    std::vector<Mob> mobs = std::move(g_pending);
    g_pending.clear();
    std::map<uint32_t, Mob> next;
    for (Mob& m : mobs) {
        if (next.count(m.addr)) continue;
        auto it = g_last.find(m.addr);
        if (it == g_last.end()) {
            m.stateSince = g_frame;
            g_history[m.addr].push_back({g_frame, m.state});
            char b[192];
            std::snprintf(b, sizeof(b), "appears: enemy %d ai %d, %s at %.1f %.1f %.1f, r %.2f notice %.1f atk %.1f/%.1f/%.1f",
                          m.enemyId, m.aiType, MobStateName(m.state), m.pos[0], m.pos[1], m.pos[2], m.radius, m.row.notice,
                          m.row.atk[0], m.row.atk[1], m.row.atk[2]);
            PushEvent(m.addr, b);
        } else if (it->second.state != m.state) {
            m.stateSince = g_frame;
            auto& h = g_history[m.addr];
            h.push_back({g_frame, m.state});
            while (h.size() > 64) h.pop_front();
        } else {
            m.stateSince = it->second.stateSince;
        }
        next[m.addr] = m;
    }
    for (auto& [addr, m] : g_last)
        if (!next.count(addr)) {
            PushEvent(addr, "gone");
            g_history.erase(addr);
            g_conds.erase(addr);
            g_fired.erase(addr);
        }
    g_last = std::move(next);
    g_mobs.clear();
    for (auto& [addr, m] : g_last) g_mobs.push_back(m);
    for (auto it = g_planners.begin(); it != g_planners.end();)
        it = g_frame - it->second.frame > 120 ? g_planners.erase(it) : std::next(it);
    if (Trace() && g_frame % 300 == 1)
        RT_LOG(RT_TAG_HLE) << "[opua] ai: frame " << g_frame << " zones " << g_zones.size() << " mobs " << g_mobs.size() << " planners "
                           << g_planners.size() << " player " << g_playerPos[0] << " " << g_playerPos[1] << " " << g_playerPos[2]
                           << " camera " << (g_camera.ok ? "ok" : "no") << std::endl;
}

// The first hook of each GX frame (spawn zones, an enemy update or a CharaAI update) takes the snapshot: Vs. Mode and
// boss fights run no spawn-zone update.
uint32_t g_tickGx = ~0u;
void Tick(const CpuContext& c) {
    const uint32_t gx = static_cast<uint32_t>(g_gxFrameCount);
    if (gx == g_tickGx) return;
    g_tickGx = gx;
    FrameHook(c);
}

}  // namespace

// After EnemyObj::TaskUpdate (dev_pages.cpp's wrapper): this enemy's state as its update left it.
void OnEnemy(const CpuContext& c, uint32_t e) {
    if ((!g_settings.view && !Trace()) || !GuestPtr(e)) return;
    Tick(c);
    const uint32_t mgr = Deref(kEnemyManagerPtr);
    Mob m;
    m.addr = e;
    m.enemyId = S32(e + 0x64);
    m.aiType = S32(e + 0x68);
    m.state = S32(e + 0x6C);
    m.flags = Memory::Read32(e + 0x78);
    m.timer = S32(e + 0x7C);
    m.events = Memory::Read32(e + 0x8C);
    m.perception = Memory::Read32(e + 0xB8);
    m.dist = F32(e + 0x104);
    for (int k = 0; k < 3; ++k) m.home[k] = F32(e + 0x178 + 4 * k);
    m.attackKind = S32(e + 0x1E0);
    m.cooldown = S32(e + 0x1FC);
    m.target = Deref(e + 0x21C);
    m.zone = Deref(e + 0x234);
    ReadPos(e, m.pos);
    if (GuestPtr(m.target)) {
        const uint32_t post = Deref(Deref(m.target) + 0x58);
        if (GuestPtr(post)) for (int k = 0; k < 3; ++k) m.targetPos[k] = F32(post + 0x10 + 4 * k);
    }
    const uint32_t cls = Memory::Read32(e + 0x5C);
    if (GuestPtr(mgr) && cls < 17) m.radius = F32(mgr + 0x7C + cls * 0x14);
    m.row = ReadAiRow(mgr, m.aiType);
    ReadHp(e, m.hp, m.hpMax);
    const uint32_t euler = OpuaGuest::Call(c, kGetEuler, {e});
    if (GuestPtr(euler)) m.yaw = static_cast<float>(Memory::Read32(euler + 4) & 0xFFFF) * 2 * kPi / 65536.f;
    std::lock_guard<std::mutex> lock(g_mutex);
    g_pending.push_back(m);
}

namespace {

using OpuaText::Pick;

// `label` also names the switch in the log.
OpuaDev::Row Switch(const char* label, const char16_t* labelJa, std::string desc, bool& v) {
    OpuaDev::Row r;
    r.label = Pick(label, labelJa);
    r.desc = std::move(desc);
    r.value = v ? "ON" : "OFF";
    r.rgb = v ? kOn : kOff;
    bool* p = &v;
    const std::string name = label;
    r.toggle = [p, name](const CpuContext&) {
        *p = !*p;
        RT_LOG(RT_TAG_HLE) << "[opua] ai: " << name << " " << (*p ? "on" : "off") << std::endl;
    };
    return r;
}

std::vector<OpuaDev::Row> Rows(const CpuContext&) {
    Settings& s = g_settings;
    std::vector<OpuaDev::Row> rows;
    rows.push_back(Switch("View", u"表示", Pick("Show what each enemy's AI looks at and picks.", u"敵のＡＩが見ている物と行動を表示する。"), s.view));
    rows.push_back(Switch("Mob rings", u"敵の範囲", Pick("A mob's AI ranges at its feet and its facing cone; lit while you are inside.", u"敵の足元にＡＩの範囲と視界を表示。中に入ると光る。"), s.mobRings));
    rows.push_back(Switch("Group rings", u"出現範囲", Pick("An enemy zone's spawn ranges; lit while you are inside.", u"敵の出現範囲を表示。中に入ると光る。"), s.groupRings));
    rows.push_back(Switch("Boss rings", u"ボスの間合い", Pick("The distance a boss or CPU AI keeps to its target.", u"ボスやＣＰＵが相手と保つ距離を表示。"), s.bossRings));
    rows.push_back(Switch("Target lines", u"ターゲット線", Pick("A line from each enemy to its target, coloured by its state; the home point.", u"敵から狙う相手への線と元の位置を表示。"), s.lines));
    rows.push_back(Switch("Labels", u"ラベル", Pick("The state and AI type above each enemy.", u"敵の上に状態とＡＩの種類を表示。"), s.labels));
    rows.push_back(Switch("Inspector", u"詳細", Pick("The nearest enemy's state, ranges, what it sees and its transitions.", u"一番近い敵の状態、範囲、視界、変化を表示。"), s.inspector));
    rows.push_back(Switch("Planner", u"行動計画", Pick("The boss or CPU AI: its behaviour, best node, target and distance.", u"ボスやＣＰＵの行動、相手、距離を表示。"), s.planner));
    rows.push_back(Switch("Decision log", u"行動ログ", Pick("Every state change and decision, newest first.", u"状態の変化と判断を新しい順に表示。"), s.log));
    rows.push_back(Switch("Timeline", u"タイムライン", Pick("Each enemy's state over the last 10 seconds.", u"敵ごとの状態を直近１０秒分表示。"), s.timeline));
    return rows;
}

}  // namespace

std::shared_ptr<OpuaDev::Page> AiPage() {
    auto p = std::make_shared<OpuaDev::Page>();
    p->title = "AI";
    p->help = Pick("A: switch", u"Ａ：切り替え");
    p->rows = Rows;
    return p;
}

// --- Game-thread hooks ------------------------------------------------------------------------------------------
namespace {
bool On() { return g_settings.view || Trace(); }
}  // namespace

void EvaluateNodeHook(CpuContext* ctx) {
    const uint32_t node = ctx->gpr[3], e = ctx->gpr[4];
    if (!On() || !GuestPtr(node)) { GuestFunctions::NextTranslation(MKW_GADDR(80095398))(ctx); return; }
    const uint32_t cond = Memory::Read32(node + 8);
    g_condEnemy = e;
    g_condFn = cond;
    g_condRoll = -1;
    g_lastEvent = 0;
    GuestFunctions::NextTranslation(MKW_GADDR(80095398))(ctx);
    const uint32_t state = ctx->gpr[3];
    const float roll = g_condRoll;
    const int event = g_lastEvent;
    g_condFn = g_condEnemy = 0;
    std::lock_guard<std::mutex> lock(g_mutex);
    CondResult& r = g_conds[e][cond];
    r.frame = g_frame;
    r.state = state;
    r.roll = roll;
    if (state) g_fired[e] = {g_frame, cond, static_cast<uint32_t>(event), roll};
}

void MapEventHook(CpuContext* ctx) {
    const int event = static_cast<int>(ctx->gpr[4]);
    GuestFunctions::NextTranslation(MKW_GADDR(8008D020))(ctx);
    g_lastEvent = event;
}

void ChangeStateHook(CpuContext* ctx) {
    const uint32_t e = ctx->gpr[3];
    const int want = static_cast<int>(ctx->gpr[4]);
    const int before = On() && GuestPtr(e) ? S32(e + 0x6C) : -1;
    GuestFunctions::NextTranslation(MKW_GADDR(8008D1D4))(ctx);
    if (before < 0) return;
    const int after = S32(e + 0x6C);
    if (after == before) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    char b[192];
    const auto it = g_fired.find(e);
    if (it != g_fired.end() && it->second.frame == g_frame && want == after) {
        const Fired& f = it->second;
        if (f.roll >= 0)
            std::snprintf(b, sizeof(b), "%s -> %s: %s event %u, roll %.1f", MobStateName(before), MobStateName(after),
                          CondName(f.cond), f.event, f.roll);
        else
            std::snprintf(b, sizeof(b), "%s -> %s: %s event %u", MobStateName(before), MobStateName(after), CondName(f.cond), f.event);
        g_fired.erase(it);
    } else {
        std::snprintf(b, sizeof(b), "%s -> %s (forced)", MobStateName(before), MobStateName(after));
    }
    PushEvent(e, b);
}

void RandHook(CpuContext* ctx) {
    GuestFunctions::NextTranslation(MKW_GADDR(8025AB84))(ctx);
    if (g_condFn) g_condRoll = 100.f * static_cast<float>(ctx->gpr[3]) / 4294967296.f;
}

void PlannerHook(CpuContext* ctx) {
    const uint32_t ai = ctx->gpr[3];
    const CpuContext c = *ctx;
    GuestFunctions::NextTranslation(MKW_GADDR(8012C914))(ctx);
    if (!On() || !GuestPtr(ai)) return;
    Tick(c);
    Planner p;
    p.ai = ai;
    p.owner = Deref(ai + 0x14);
    p.target = Deref(ai + 0x18);
    p.hasTarget = Memory::Read8(ai + 0x28) != 0;
    p.dist = F32(ai + 0x3C);
    p.yawDeg = static_cast<float>(S32(ai + 0x50)) * 360.f / 65536.f;
    p.bestScore = F32(ai + 0x5C);
    p.bestNode = Deref(ai + 0x60);
    p.bestBeh = GuestPtr(p.bestNode) ? Memory::Read32(p.bestNode + 0x14) : 0;
    const uint32_t fsm = Deref(ai);
    p.running = GuestPtr(fsm) ? Memory::Read32(fsm + 4) : 0;
    for (int g = 0; g < 2; ++g) {
        const uint32_t group = Deref(ai + (g == 0 ? 8 : 4));
        int guard = 0;
        for (uint32_t n = GuestPtr(group) ? Deref(group + 0x10) : 0; GuestPtr(n) && guard < 48; n = Deref(n + 4), ++guard)
        {
            const uint32_t beh = Memory::Read32(n + 0x14);
            const uint32_t id = GuestPtr(beh) ? Memory::Read32(beh + 0x18) : 0xFFFFFFFF;
            p.nodes[g].push_back({n, beh, id, F32(n + 0x18), S32(n + 0x1C)});
            p.ids[beh] = id;
        }
    }
    if (GuestPtr(p.owner)) { ReadPos(p.owner, p.pos); ReadHp(p.owner, p.hp, p.hpMax); }
    if (GuestPtr(p.target)) ReadPos(p.target, p.targetPos);
    std::lock_guard<std::mutex> lock(g_mutex);
    p.frame = g_frame;
    auto it = g_planners.find(ai);
    char b[160];
    if (it == g_planners.end()) {
        std::snprintf(b, sizeof(b), "planner seen: CharaAI %08X, %zu global / %zu behaviour nodes", ai, p.nodes[0].size(), p.nodes[1].size());
        PushEvent(p.owner, b);
        if (Trace())
            for (int g = 0; g < 2; ++g)
                for (size_t i = 0; i < p.nodes[g].size(); ++i) {
                    std::string w;
                    char t[12];
                    const uint32_t n = p.nodes[g][i].node, beh = p.nodes[g][i].beh;
                    for (uint32_t o = 0; o < 0x20; o += 4) { std::snprintf(t, sizeof(t), " %08X", Memory::Read32(n + o)); w += t; }
                    w += " | beh";
                    for (uint32_t o = 0; GuestPtr(beh) && o < 0x30; o += 4) { std::snprintf(t, sizeof(t), " %08X", Memory::Read32(beh + o)); w += t; }
                    RT_LOG(RT_TAG_HLE) << "[opua] ai: node " << (g ? "B" : "G") << i << w << std::endl;
                }
    } else if (it->second.running != p.running) {
        std::snprintf(b, sizeof(b), "planner: %s -> %s (best %.2f, d %.2f, yaw %.0f)", p.Name(it->second.running).c_str(),
                      p.Name(p.running).c_str(), p.bestScore, p.dist, p.yawDeg);
        PushEvent(p.owner, b);
    }
    g_planners[ai] = std::move(p);
}

// --- Overlay ----------------------------------------------------------------------------------------------------
namespace {

ImVec4 Rgb(uint32_t rgb, float a = 1) {
    return ImVec4(((rgb >> 16) & 0xFF) / 255.f, ((rgb >> 8) & 0xFF) / 255.f, (rgb & 0xFF) / 255.f, a);
}
ImU32 Col(uint32_t rgb, int a) { return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, a); }

constexpr ImGuiWindowFlags kPanel = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing |
                                    ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings |
                                    ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoTitleBar;

// World -> window pixels: clip = P * (V * p); the picture fills the window.
bool Project(const float* p, ImVec2& out) {
    const Camera& c = g_camera;
    if (!c.ok) return false;
    float v[4];
    for (int r = 0; r < 3; ++r) v[r] = c.view[r * 4] * p[0] + c.view[r * 4 + 1] * p[1] + c.view[r * 4 + 2] * p[2] + c.view[r * 4 + 3];
    v[3] = 1;
    float clip[4];
    for (int r = 0; r < 4; ++r) clip[r] = c.proj[r * 4] * v[0] + c.proj[r * 4 + 1] * v[1] + c.proj[r * 4 + 2] * v[2] + c.proj[r * 4 + 3] * v[3];
    if (clip[3] < 0.05f) return false;
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    out = ImVec2((clip[0] / clip[3] * 0.5f + 0.5f) * size.x, (0.5f - clip[1] / clip[3] * 0.5f) * size.y);
    return std::fabs(out.x) < 8 * size.x && std::fabs(out.y) < 8 * size.y;
}

// A horizontal arc (yaw convention atan2(x, z): 0 = +z) at y; filled as a fan from the centre when fill > 0.
void Arc(ImDrawList* dl, const float* c, float r, uint32_t rgb, int a, float thick, int fill = 0, float a0 = 0, float sweep = 2 * kPi) {
    if (!(r > 0) || r > 200) return;
    const int n = std::max(8, static_cast<int>(48 * sweep / (2 * kPi)));
    std::vector<ImVec2> pts;
    pts.reserve(n + 2);
    for (int i = 0; i <= n; ++i) {
        const float t = a0 + sweep * i / n;
        const float p[3] = {c[0] + r * std::sin(t), c[1], c[2] + r * std::cos(t)};
        ImVec2 s;
        if (!Project(p, s)) return;
        pts.push_back(s);
    }
    const bool full = sweep >= 2 * kPi - 1e-3f;
    if (fill > 0) {
        ImVec2 cs;
        if (!Project(c, cs)) return;
        for (int i = 0; i < n; ++i) dl->AddTriangleFilled(cs, pts[i], pts[i + 1], Col(rgb, fill));
    }
    if (full) pts.pop_back();
    dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), Col(rgb, a), full ? ImDrawFlags_Closed : 0, thick);
}

void Line3(ImDrawList* dl, const float* a, const float* b, uint32_t rgb, int alpha, float thick) {
    ImVec2 sa, sb;
    if (Project(a, sa) && Project(b, sb)) dl->AddLine(sa, sb, Col(rgb, alpha), thick);
}

void Label(ImDrawList* dl, const float* at, const char* text, uint32_t rgb) {
    ImVec2 s;
    if (!Project(at, s)) return;
    const ImVec2 sz = ImGui::CalcTextSize(text);
    const ImVec2 o(s.x - sz.x / 2, s.y - sz.y);
    dl->AddRectFilled(ImVec2(o.x - 3, o.y - 1), ImVec2(o.x + sz.x + 3, o.y + sz.y + 1), IM_COL32(16, 20, 24, 160), 3);
    dl->AddText(o, Col(rgb, 255), text);
}

float HDist(const float* a, const float* b) { const float dx = a[0] - b[0], dz = a[2] - b[2]; return std::sqrt(dx * dx + dz * dz); }

void DrawMob(ImDrawList* dl, const Mob& m, int index) {
    if (m.state == 13 || m.state == 14 || m.state == 17) return;  // down / dying
    const float c[3] = {m.pos[0], m.pos[1] + 0.05f, m.pos[2]};
    const uint32_t bits = m.perception;
    const float r = m.radius;
    if (g_settings.mobRings && m.row.ok) {
        struct RingDef { float radius; uint32_t bit, rgb; };
        const RingDef rings[] = {
            {r + m.row.notice, 0x40000000, 0x9FB4C4},   // notice
            {r + m.row.r18, 0x00200000, 0x6AB0FF},      // radius +0x18
            {r + m.row.atk[0], 0x08000000, 0xFF4A4A},   // attack band 0
            {r + m.row.atk[1], 0x04000000, 0xFF9A3C},   // 1
            {r + m.row.atk[2], 0x02000000, 0xFFE25A},   // 2
        };
        for (const RingDef& d : rings) {
            if (d.radius <= r || d.radius > 40) continue;
            const bool in = (bits & d.bit) != 0;
            Arc(dl, c, d.radius, d.rgb, in ? 255 : 150, in ? 2.5f : 1.2f, in ? 40 : 0);
        }
        if (m.row.chaseMax > 0 && r + m.row.chaseMax < 40) {
            const bool in = (bits & 0x00040000) != 0;
            Arc(dl, c, r + m.row.chaseMin, 0xC080FF, in ? 220 : 110, 1.0f);
            Arc(dl, c, r + m.row.chaseMax, 0xC080FF, in ? 220 : 110, 1.0f);
        }
        // The 45-degree facing check of the attack request (EnemyObj::UpdatePerception: bit 0x10000000).
        const float reach = r + std::max({m.row.atk[0], m.row.atk[1], m.row.atk[2], 1.f});
        if (reach < 40) Arc(dl, c, std::min(reach, 12.f), 0xFFFFFF, 120, 1.0f, (bits & 0x10000000) ? 70 : 30, m.yaw - kPi / 4, kPi / 2);
    }
    if (g_settings.lines) {
        const float from[3] = {m.pos[0], m.pos[1] + 1.0f, m.pos[2]};
        if (GuestPtr(m.target) && m.dist < 40) {
            const float to[3] = {m.targetPos[0], m.targetPos[1] + 1.0f, m.targetPos[2]};
            Line3(dl, from, to, MobStateRgb(m.state), 210, 2.0f);
        }
        const float home[3] = {m.home[0], m.home[1] + 0.05f, m.home[2]};
        Arc(dl, home, 0.35f, 0xFFFFFF, 140, 1.5f);
        if (HDist(m.pos, m.home) > 1.f && m.state == 38) Line3(dl, from, home, 0xFFFFFF, 150, 1.5f);
    }
    if (g_settings.labels && m.dist < 30) {
        char b[64];
        std::snprintf(b, sizeof(b), "%s AI%d K%d", MobStateName(m.state), m.aiType, m.attackKind);
        const float at[3] = {m.pos[0], m.pos[1] + 1.9f + 0.28f * (index % 4), m.pos[2]};
        Label(dl, at, b, MobStateRgb(m.state));
    }
}

void DrawZone(ImDrawList* dl, const Zone& z) {
    if (!g_settings.groupRings || z.dist > 80) return;
    const float c[3] = {z.center[0], z.center[1] + 0.05f, z.center[2]};
    const uint32_t rgbs[4] = {0x44AACC, 0x8866CC, 0x66CC88, 0x3388AA};
    for (int k = 0; k < 4; ++k) {
        if (z.r[k] <= 0.2f || z.r[k] > 150) continue;
        const bool in = z.dist < z.r[k];
        Arc(dl, c, z.r[k], rgbs[k], in ? (z.active ? 230 : 160) : 90, in ? 2.5f : 1.2f);
    }
    if (g_settings.labels && z.dist < 40) {
        char b[48];
        std::snprintf(b, sizeof(b), "zone %s%s", Hex(z.addr & 0xFFFFF).c_str(), z.active ? " active" : "");
        Label(dl, c, b, 0x66CC88);
    }
}

void DrawPlannerMarks(ImDrawList* dl, const Planner& p) {
    if (!GuestPtr(p.owner)) return;
    const float c[3] = {p.pos[0], p.pos[1] + 0.05f, p.pos[2]};
    if (g_settings.bossRings && p.hasTarget && p.dist > 0 && p.dist < 60) Arc(dl, c, p.dist, 0xDDAA66, 160, 1.5f);
    if (g_settings.lines && p.hasTarget) {
        const float from[3] = {p.pos[0], p.pos[1] + 1.2f, p.pos[2]}, to[3] = {p.targetPos[0], p.targetPos[1] + 1.2f, p.targetPos[2]};
        Line3(dl, from, to, 0xFFE25A, 210, 2.5f);
    }
    if (g_settings.labels) {
        char b[64];
        std::snprintf(b, sizeof(b), "AI %s  best %s %.2f", p.Name(p.running).c_str(), p.Name(p.bestBeh).c_str(), p.bestScore);
        const float at[3] = {p.pos[0], p.pos[1] + 3.0f, p.pos[2]};
        Label(dl, at, b, 0xFFE25A);
    }
}

const Mob* Focus() {
    const Mob* best = nullptr;
    for (const Mob& m : g_mobs)
        if (m.state != 13 && m.state != 14 && m.state != 17 && (!best || m.dist < best->dist)) best = &m;
    return best;
}

void DrawInspector(const Mob& m) {
    ImGui::SetNextWindowPos(ImVec2(10, 110), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.6f);
    if (!ImGui::Begin("AI Inspector", nullptr, kPanel)) { ImGui::End(); return; }
    ImGui::TextColored(Rgb(MobStateRgb(m.state)), "%s (%d)  %.1f s  enemy %08X", MobStateName(m.state), m.state,
                       (g_frame - m.stateSince) / 60.f, m.addr);
    ImGui::Text("id %d  ai %d  r %.2f  d %.2f  kind %d  HP %.0f/%.0f", m.enemyId, m.aiType, m.radius, m.dist, m.attackKind, m.hp, m.hpMax);
    ImGui::Text("timer %d ms  cooldown %d  flags %08X  events %08X", m.timer, m.cooldown, m.flags, m.events);
    std::string bits;
    for (const BitName& b : kPerceptionBits)
        if (m.perception & b.bit) { if (!bits.empty()) bits += ", "; bits += b.name; }
    ImGui::TextWrapped("sees: %s", bits.empty() ? "-" : bits.c_str());
    if (m.row.ok)
        ImGui::Text("notice %.1f  keep %.1f  atk %.1f/%.0f%%  %.1f/%.0f%%  %.1f/%.0f%%  chase %.1f..%.1f %.0f%%", m.row.notice,
                    m.row.keep, m.row.atk[0], m.row.chance[0], m.row.atk[1], m.row.chance[1], m.row.atk[2], m.row.chance[2],
                    m.row.chaseMin, m.row.chaseMax, m.row.chaseChance);
    // The conds evaluated for this enemy in the last frames, in address order, with what each returned.
    const auto it = g_conds.find(m.addr);
    if (it != g_conds.end()) {
        ImGui::Separator();
        for (const auto& [fn, r] : it->second) {
            if (g_frame - r.frame > 3) continue;
            char tail[48] = "";
            if (r.roll >= 0) std::snprintf(tail, sizeof(tail), "  roll %.1f", r.roll);
            ImGui::TextColored(r.state ? Rgb(kOn) : Rgb(kOff), "%-18s %s%s", CondName(fn),
                               r.state ? (std::string("-> ") + MobStateName(static_cast<int>(r.state))).c_str() : "no", tail);
        }
    }
    ImGui::End();
}

void DrawPlanner(const Planner& p, float y) {
    ImGui::SetNextWindowPos(ImVec2(10, y), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.6f);
    char title[32];
    std::snprintf(title, sizeof(title), "AI Planner %08X", p.ai);
    if (!ImGui::Begin(title, nullptr, kPanel)) { ImGui::End(); return; }
    ImGui::TextColored(Rgb(0xFFE25A), "CharaAI %08X  owner %08X  running %s  HP %.0f/%.0f", p.ai, p.owner, p.Name(p.running).c_str(),
                       p.hp, p.hpMax);
    ImGui::Text("target %s  d %.2f  yaw %.0f deg  best %s score %.2f", p.hasTarget ? "yes" : "no", p.dist, p.yawDeg,
                p.Name(p.bestBeh).c_str(), p.bestScore);
    for (int g = 0; g < 2; ++g) {
        std::string line = g == 0 ? "global:" : "behaviour:";
        for (const Planner::Node& n : p.nodes[g]) {
            const std::string name = Planner::IdName(n.id);
            line += n.beh == p.running ? " <" + name + ">" : n.node == p.bestNode ? " [" + name + "]" : " " + name;
        }
        ImGui::TextWrapped("%s", line.c_str());
    }
    ImGui::TextDisabled("<running>  [best scored]; ids from the behaviour object +0x18, atkN = attack slot N");
    ImGui::End();
}

void DrawLog() {
    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - 10, 40), ImGuiCond_Always, ImVec2(1, 0));
    ImGui::SetNextWindowBgAlpha(0.6f);
    if (!ImGui::Begin("AI Log", nullptr, kPanel)) { ImGui::End(); return; }
    int shown = 0;
    for (auto it = g_log.rbegin(); it != g_log.rend() && shown < 12; ++it, ++shown) {
        const float age = (g_frame - it->frame) / 60.f;
        const std::string tail = it->count > 1 ? " x" + std::to_string(it->count) : "";
        ImGui::TextColored(ImVec4(1, 1, 1, std::max(0.35f, 1 - age / 20)), "%5.1fs %05X %s%s", age, it->who & 0xFFFFF, it->text.c_str(),
                           tail.c_str());
    }
    if (!shown) ImGui::TextDisabled("AI log: no decisions yet");
    ImGui::End();
}

void DrawTimeline() {
    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y - 10), ImGuiCond_Always, ImVec2(0.5f, 1));
    ImGui::SetNextWindowBgAlpha(0.6f);
    if (!ImGui::Begin("AI Timeline", nullptr, kPanel)) { ImGui::End(); return; }
    constexpr float w = 480, h = 10;
    constexpr uint32_t span = 600;  // 10 s at 60 Hz
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (const Mob& m : g_mobs) {
        auto it = g_history.find(m.addr);
        if (it == g_history.end()) continue;
        const ImVec2 o = ImGui::GetCursorScreenPos();
        const auto& h2 = it->second;
        for (size_t i = 0; i < h2.size(); ++i) {
            const uint32_t from = h2[i].first, to = i + 1 < h2.size() ? h2[i + 1].first : g_frame;
            if (to + span < g_frame) continue;
            const uint32_t start = std::max(from, g_frame > span ? g_frame - span : 0u);
            const float x0 = w - (g_frame - start) * w / span, x1 = w - (g_frame - to) * w / span;
            dl->AddRectFilled(ImVec2(o.x + x0, o.y), ImVec2(o.x + x1, o.y + h), Col(MobStateRgb(h2[i].second), 255));
        }
        ImGui::Dummy(ImVec2(w, h + 2));
    }
    ImGui::TextDisabled("last 10 s; grey idle, orange closing in, red attack, blue down");
    ImGui::End();
}

}  // namespace

void DrawPanels() {
    if (!g_settings.view) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    // Marks only while the field runs (the frame hook ran in the last few frames): menus and cutscenes hide them.
    const bool live = static_cast<uint32_t>(g_gxFrameCount) - g_snapGx < 4;
    if (live) {
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        for (const Zone& z : g_zones) DrawZone(dl, z);
        for (size_t i = 0; i < g_mobs.size(); ++i) DrawMob(dl, g_mobs[i], static_cast<int>(i));
        for (const auto& [ai, p] : g_planners)
            if (g_frame - p.frame < 4) DrawPlannerMarks(dl, p);
    }
    const Mob* focus = live ? Focus() : nullptr;
    if (g_settings.inspector && focus) DrawInspector(*focus);
    if (g_settings.planner && live) {
        float y = g_settings.inspector && focus ? 420.f : 110.f;
        for (const auto& [ai, p] : g_planners) {
            if (g_frame - p.frame > 4) continue;
            DrawPlanner(p, y);
            y += 110;
        }
    }
    if (g_settings.log) DrawLog();
    if (g_settings.timeline && live) DrawTimeline();
}

// OPUA_AI_VIEW=1 switches the view on at start (tests); OPUA_AI_VIEW=marks without the panels.
namespace {
struct EnvInit {
    EnvInit() {
        if (const char* v = std::getenv("OPUA_AI_VIEW"); v && *v && *v != '0') {
            g_settings.view = true;
            g_settings.timeline = true;
            if (std::string_view(v) == "marks")
                g_settings.inspector = g_settings.planner = g_settings.log = g_settings.timeline = false;
        }
    }
} g_envInit;
}  // namespace

void FrameHookPublic(const CpuContext& c) { Tick(c); }

}  // namespace OpuaAiView

void OpuaDev_DrawOverlays() { OpuaAiView::DrawPanels(); }

// --- Wrappers -----------------------------------------------------------------------------------------------------
// EnemyManager::UpdateSpawnZones 800887B8: once per field frame (EnemyManager::TaskUpdate phase 2), even with no enemy.
extern "C" void OpuaAi_UpdateSpawnZones(CpuContext* ctx) {
    const CpuContext c = *ctx;
    GuestFunctions::NextTranslation(MKW_GADDR(800887B8))(ctx);
    try { OpuaAiView::FrameHookPublic(c); } catch (...) {}
}
REGISTER_NATIVE_WRAPPER_AS(0x800887B8, OpuaAi_UpdateSpawnZones, "OpuaAi_UpdateSpawnZones");

extern "C" void OpuaAi_EvaluateNode(CpuContext* ctx) { OpuaAiView::EvaluateNodeHook(ctx); }
REGISTER_NATIVE_WRAPPER_AS(0x80095398, OpuaAi_EvaluateNode, "OpuaAi_EvaluateNode");

extern "C" void OpuaAi_MapEventToState(CpuContext* ctx) { OpuaAiView::MapEventHook(ctx); }
REGISTER_NATIVE_WRAPPER_AS(0x8008D020, OpuaAi_MapEventToState, "OpuaAi_MapEventToState");

extern "C" void OpuaAi_ChangeState(CpuContext* ctx) { OpuaAiView::ChangeStateHook(ctx); }
REGISTER_NATIVE_WRAPPER_AS(0x8008D1D4, OpuaAi_ChangeState, "OpuaAi_ChangeState");

extern "C" void OpuaAi_RandNextU32(CpuContext* ctx) { OpuaAiView::RandHook(ctx); }
REGISTER_NATIVE_WRAPPER_AS(0x8025AB84, OpuaAi_RandNextU32, "OpuaAi_RandNextU32");

extern "C" void OpuaAi_CharaAIUpdate(CpuContext* ctx) { OpuaAiView::PlannerHook(ctx); }
REGISTER_NATIVE_WRAPPER_AS(0x8012C914, OpuaAi_CharaAIUpdate, "OpuaAi_CharaAIUpdate");
