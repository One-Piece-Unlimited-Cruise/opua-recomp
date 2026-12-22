// Cheats and Debug entries in OPUA's pause menu (not in the game; the Unlimited Cruise recompilations' Cheats and
// Debug buttons: Cheats > General / Items, Debug > AI; [game] dev_menu, OPUA_HLE_DEV_MENU=0 off). Built from the game's
// own classes the way the game builds them (vault entities/pause-menu): the pause menu (WindowPauseMenu, 0xD8 bytes,
// 7 rows {text node, ALWidget} at +0xA0) gets its rows 30 apart instead of 40, an 8th row "Cheats" and a 9th row
// "Debug"; each opens the Monument List page (WindowSteleList) with its table and strings pointed at ours.
//   Pitch      BuildRows 800e0d24 and ReturnToTop 800e07dc read the one pitch 40.0 at 0x8044CC84 (r2-0x66FC, shared
//              with WindowItemEquip): it is 30.0 while they run (9 rows over the 7 rows' 240 px).
//   Rows 7, 8  the menu is allocated 0xE8 instead of 0xD8 (allocator 80215208 called from FieldMenu::PauseMenuStart
//              80018390 with func 0x80360644, line 0x383), so rows[7] sits at +0xD8 / +0xDC and rows[8] at +0xE0 /
//              +0xE4. After BuildRows they are built as BuildRows builds a row (text node at (56, 108 + pitch * i),
//              widget at y + 11, owner, focus / unfocus 800e0a54 / 800e0a74, +0x134 = i) and linked into the Up / Down
//              ring (6 - 7 - 8 - 0). Their decide callback is TreasureMapMenuSelectFunc 800e0524, whose wrapper
//              branches on +0x134 == 7 / 8. OnRowDecided 800e05dc and ReturnToTop index rows[row] (+0xA0 + 8 * row)
//              and loop over rows 0..6, Close 800e32e0 and DestroyRows 800e14d4 over 7 rows: their wrappers hide /
//              restore / free rows 7 and 8.
//   Page       as SteleListMenuSelectFunc 800e046c: OnRowDecided(menu, i, 1), the map panel hidden, WindowSteleList
//              (0x84, Construct 8013465c) at menu +0x44 with close fn OnSteleListPageClosed 800e2e84, state +0x24 = i
//              (it calls ReturnToTop(menu, state), which refocuses rows[i]). WindowPauseMenu::Update 800dfdcc treats
//              states 7 / 8 as the top (B closes the menu), so it runs with state 5 (Monument List open) while the
//              page lives.
//   Rows       the page reads *(0x8044A300) (a monument table: +0 count, +4 records of 0x14 with name / description
//              STRT ids at +4 / +8, found bytes at +0xC + i) and Project::GetStr 80043c6c. While the page lives the
//              pointer is our table in code cave CC-001 (0x80005BF4-0x800060BF, after an exception vector; vault
//              entities/main-dol-layout) with ids 0x7FFF0000 + n, and the GetStr wrapper returns our strings for them.
//   A / B      WindowSteleList::Update 801347c8 (PadIntf::GetTrig 8004a8e0 on *(*(0x803E59B4) + 0xF8); A 0x10, B
//              0x20): A on General opens the switches, A on a switch toggles it; B in General goes back to Cheats (the
//              page's own B, which closes it, is held off by clearing its close fn +0x80 for the call).
#include "dev_pages.h"
#include "hle_stubs.h"
#include "abi_bridge.h"
#include "game_text.h"
#include "guest_call.h"
#include "guest_function_imports.h"
#include "memory.h"
#include "runtime_config.h"
#include "runtime_log.h"
#include "hle/opua/opua_hle_switch.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {

using OpuaGuest::Call;

const uint32_t kAlloc = MKW_GADDR(80215208);
const uint32_t kPauseAllocFunc = MKW_GADDR(80360644);
// WindowPauseMenu in RIPJAF lacks one word before +0x24: 0xD4 bytes, every field this file uses 4 lower (rows at +0x9C;
// BuildRows 800dc0e4, Update 800db280), and its allocation is line 0x372 (80017ec0). M(off) takes the RIPEAF offset.
// The other classes used here (WindowSteleList, WindowMenuItem, the item grid, WindowNumberSelect) are laid out alike.
const uint32_t kMenuShift = OpuaText::Japanese() ? 4 : 0;
uint32_t M(uint32_t off) { return off - kMenuShift; }
const uint32_t kPauseAllocLine = OpuaText::Japanese() ? 0x372 : 0x383;
const uint32_t kGameMenuSize = 0xD8 - kMenuShift, kMenuSize = kGameMenuSize + 0x10;  // room for rows 7 and 8
constexpr uint32_t kCheatsRow = 7, kDebugRow = 8;
const uint32_t kBuildRows = MKW_GADDR(800E0D24), kReturnToTop = MKW_GADDR(800E07DC), kOnRowDecided = MKW_GADDR(800E05DC), kClose = MKW_GADDR(800E32E0),
                   kDestroyRows = MKW_GADDR(800E14D4), kTreasureSelect = MKW_GADDR(800E0524), kPauseUpdate = MKW_GADDR(800DFDCC);
const uint32_t kSteleConstruct = MKW_GADDR(8013465C), kSteleUpdate = MKW_GADDR(801347C8), kSteleRefresh = MKW_GADDR(80134E60), kSteleClosed = MKW_GADDR(800E2E84);
const uint32_t kGetStr = MKW_GADDR(80043C6C), kGetTrig = MKW_GADDR(8004A8E0), kPlaySe = MKW_GADDR(8004656C);
const uint32_t kPitchAddr = MKW_GADDR(8044CC84);
constexpr float kPitch = 30.f, kGamePitch = 40.f;
const uint32_t kSteleTablePtr = MKW_GADDR(8044A300);
const uint32_t kCursorRow = MKW_GADDR(8044A2A4);  // the row BuildRows focuses (r13-0x679C)
// Text helpers BuildRows uses.
const uint32_t kGetFontPtr = MKW_GADDR(800CFFD8), kTextCreate = MKW_GADDR(80264208), kGetHandle = MKW_GADDR(80009070), kPrintf = MKW_GADDR(802640BC),
                   kSetFlagF7 = MKW_GADDR(800E12E4), kSetParam154 = MKW_GADDR(800E12FC), kColorSet = MKW_GADDR(800141BC), kSetColor12C = MKW_GADDR(800E1314),
                   kSetGradient = MKW_GADDR(800BA198), kSetPrio = MKW_GADDR(800248B8), kSetPosition = MKW_GADDR(800090B8), kSetScaleAlpha = MKW_GADDR(8022E974),
                   kWidgetCreate = MKW_GADDR(800B8A48), kNodeSetXY = MKW_GADDR(8004A818), kFindChild = MKW_GADDR(8023015C), kSetEventCb = MKW_GADDR(802B6294),
                   kSetDown = MKW_GADDR(800B8BB4), kSetUp = MKW_GADDR(800B8BF4), kOnRowFocus = MKW_GADDR(800E0A54), kOnRowUnfocus = MKW_GADDR(800E0A74);
const uint32_t kWhite = MKW_GADDR(803E6B28);  // the gradient colour BuildRows gives every row (set at run time)
// Code cave CC-001 (0x80005C00-0x800060BF): the monument table (count, records pointer, found bytes for 256 rows)
// and the strings: fixed slots (the Cheats label, the level title) and a ring of slots the Project::GetStr wrapper
// fills on demand (WindowSteleList::RefreshText prints each string right after fetching it). The 0x14-byte records
// (up to 256, name / description ids at +4 / +8) are a block from the game's allocator, made once.
// The cave is at the same place in every release (projects/<release>/address_overrides.tsv).
constexpr uint32_t kTableSize = 0xC + 0x100, kStrSize = 96, kFixedSlots = 3, kRingSlots = 6;
const uint32_t kTable = MKW_GADDR(80005C00), kStrings = kTable + kTableSize;
constexpr uint32_t kSlotLabel = 0, kSlotTitle = 1, kSlotCaption = 2;  // label: written right before each print
constexpr uint32_t kMaxRows = 256, kRecordSize = 0x14;
constexpr uint32_t kIdBase = 0x7FFF0000;  // name id = kIdBase + 2 * row, description id = + 1
static_assert(kTableSize + kStrSize * (kFixedSlots + kRingSlots) <= 0x4C0, "cheats strings exceed code cave CC-001");

bool GuestPtr(uint32_t p) { return (p >= 0x80000000u && p < 0x81800000u) || (p >= 0x90000000u && p < 0x94000000u); }
uint32_t VFunc(uint32_t obj, uint32_t off) { return Memory::Read32(Memory::Read32(obj + 4) + off); }
void WriteF(uint32_t at, float f) { uint32_t b; std::memcpy(&b, &f, 4); Memory::Write32(at, b); }

bool Enabled() {
    static const bool sw = OpuaHleEnabled("OPUA_HLE_DEV_MENU");
    const char* env = std::getenv("OPUA_DEV_MENU");
    if (env) return sw && env[0] != '0';
    return sw && RuntimeConfigFile::DevMenuEnabled(true);
}

uint32_t g_bigMenu = 0;        // the pause menu allocated with room for rows 7 and 8
uint32_t g_openRow = kCheatsRow;  // the row whose page is open (its text is the page title)
uint32_t g_page = 0;           // the Cheats page (a WindowSteleList), 0 when closed
bool g_pageBuilding = false;   // Construct already prints the first row's texts, before g_page is known
uint32_t g_savedTable = 0;     // *(0x8044A300) before the page
std::vector<std::shared_ptr<OpuaDev::Page>> g_stack;  // Cheats or Debug, then the nested lists

uint32_t Str(uint32_t slot) { return kStrings + slot * kStrSize; }
uint32_t PutStr(uint32_t slot, const std::string& s) {
    const uint32_t at = Str(slot);
    const size_t n = OpuaText::FitBytes(s, kStrSize - 1);
    for (size_t i = 0; i < n; ++i) Memory::Write8(at + static_cast<uint32_t>(i), static_cast<uint8_t>(s[i]));
    Memory::Write8(at + static_cast<uint32_t>(n), 0);
    return at;
}
uint32_t g_ring = 0;
uint32_t RingStr(const std::string& s) { const uint32_t slot = kFixedSlots + (g_ring++ % kRingSlots); return PutStr(slot, s); }

// The rows of the current level: the table, the records and the host strings the GetStr wrapper serves.
std::vector<OpuaDev::Row> g_rows;
std::vector<std::string> g_names;
uint32_t g_records = 0;
std::string RowName(const OpuaDev::Row& r) {
    std::string name = r.label;
    if (!r.value.empty()) name += "  [" + r.value + "]";
    if (r.open || r.grid) name += "  >";
    return name;
}
void FillTable(const CpuContext& c) {
    if (!g_records) {
        g_records = Call(c, kAlloc, {kMaxRows * kRecordSize, MKW_GADDR(803557B6), MKW_GADDR(80363D27), 0x222});
        if (GuestPtr(g_records)) for (uint32_t k = 0; k < kMaxRows * kRecordSize; k += 4) Memory::Write32(g_records + k, 0);
        else g_records = 0;
    }
    g_rows = g_stack.back()->rows(c);
    const uint32_t n = g_records ? std::min<uint32_t>(static_cast<uint32_t>(g_rows.size()), kMaxRows) : 0;
    g_names.clear();
    for (uint32_t i = 0; i < n; ++i) g_names.push_back(RowName(g_rows[i]));
    PutStr(kSlotTitle, g_stack.back()->titleNow ? g_stack.back()->titleNow() : g_stack.back()->title);
    Memory::Write32(kTable, n);
    Memory::Write32(kTable + 4, g_records);
    Memory::Write32(kTable + 8, 0);
    for (uint32_t i = 0; i < 0x100; ++i) Memory::Write8(kTable + 0xC + i, i < n ? 3 : 0);  // found
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t rec = g_records + i * kRecordSize;
        Memory::Write32(rec + 4, kIdBase + 2 * i);
        Memory::Write32(rec + 8, kIdBase + 2 * i + 1);
    }
}
// One row's name / description changed (a switch, an item count): only the strings, no table rebuild.
void UpdateRow(const CpuContext& c, uint32_t i) {
    std::vector<OpuaDev::Row> rows = g_stack.back()->rows(c);
    if (i < rows.size() && i < g_rows.size()) { g_rows[i] = rows[i]; g_names[i] = RowName(rows[i]); }
}

// --- text and widget building, as BuildRows does it ------------------------------------------------------------------
void TextClear(const CpuContext& c, uint32_t handle) {
    const uint32_t node = Memory::Read32(handle), comp = Memory::Read32(node + 0x70);
    Call(c, VFunc(comp, 0x88), {comp});
    Call(c, VFunc(node, 0xD0), {node});
}
void TextPrint(const CpuContext& c, uint32_t handle, uint32_t str) {
    TextClear(c, handle);
    Call(c, kPrintf, {handle, str});
}
void NodeVisible(const CpuContext& c, uint32_t handle, bool on) {
    const uint32_t node = Memory::Read32(handle);
    if (GuestPtr(node)) Call(c, VFunc(node, 0xE4), {node, on ? 1u : 0u});
}
void NodePos(const CpuContext& c, uint32_t handle, float x, float y) {
    const uint32_t at = OpuaGuest::ScratchBelow(c, 16);
    WriteF(at, x); WriteF(at + 4, y); WriteF(at + 8, 0.f); WriteF(at + 12, 1.f);  // as BuildRows' stack vector
    Call(c, kSetPosition, {handle, at});
}
void TextWhite(const CpuContext& c, uint32_t handle) {
    const uint32_t rgba = OpuaGuest::ScratchBelow(c, 32);
    Call(c, kColorSet, {rgba}, {0.0, 0.0, 0.0, 1.0});
    Call(c, kSetColor12C, {handle, rgba});
    Call(c, kSetGradient, {handle, kWhite, kWhite});
}
float RowY(uint32_t menu, int row) {
    uint32_t b = Memory::Read32(menu + M(0x90)); float baseY; std::memcpy(&baseY, &b, 4);
    return baseY + kPitch * static_cast<float>(row);
}
float RowX(uint32_t menu) { uint32_t b = Memory::Read32(menu + M(0x8C)); float baseX; std::memcpy(&baseX, &b, 4); return baseX - 20.f; }

std::string RowLabel(uint32_t row) { return row == kDebugRow ? OpuaText::Pick("Debug", u"デバッグ") : OpuaText::Pick("Cheats", u"チート"); }
const char* RowName(uint32_t row) { return row == kDebugRow ? "Debug" : "Cheats"; }  // for the log
uint32_t RowText(uint32_t menu, uint32_t row) { return Memory::Read32(menu + M(0xA0) + 8 * row); }

void BuildRow(const CpuContext& c, uint32_t menu, uint32_t row) {
    PutStr(kSlotLabel, RowLabel(row));
    const uint32_t fontPtr = Call(c, kGetFontPtr, {});
    const uint32_t obj = Call(c, kTextCreate, {Memory::Read32(fontPtr)});
    const uint32_t text = Call(c, kGetHandle, {obj});
    if (!GuestPtr(text)) return;
    Memory::Write32(menu + M(0xA0) + 8 * row, text);
    TextPrint(c, text, Str(kSlotLabel));
    Call(c, kSetFlagF7, {text, 1});
    Call(c, kSetParam154, {text}, {2.0});
    TextWhite(c, text);
    const uint32_t prio = OpuaGuest::ScratchBelow(c, 8);
    Memory::Write32(prio, 0x7C000);
    Call(c, kSetPrio, {text, prio});
    NodeVisible(c, text, true);
    const float x = RowX(menu), y = RowY(menu, static_cast<int>(row));
    NodePos(c, text, x, y);
    Call(c, kSetScaleAlpha, {Memory::Read32(text)}, {1.0});
    const uint32_t widget = Call(c, kWidgetCreate, {Memory::Read32(menu + M(0x28)), 1});
    if (!GuestPtr(widget)) return;
    Memory::Write32(menu + M(0xA4) + 8 * row, widget);
    Call(c, kNodeSetXY, {widget}, {x, y + 11.0});
    const uint32_t w = Memory::Read32(widget);
    const uint32_t child = Call(c, kFindChild, {w, 0});
    if (GuestPtr(child)) Call(c, VFunc(child, 0x70), {child});
    Call(c, VFunc(w, 0xE4), {w, 1});
    Call(c, VFunc(w, 0x28), {w, menu});
    Call(c, kSetEventCb, {w, 4, kTreasureSelect});
    Memory::Write32(w + 0xEC, kOnRowFocus);
    Memory::Write32(w + 0xF0, kOnRowUnfocus);
    Memory::Write32(w + 0x134, row);
    Memory::Write32(prio, 0x7C000);
    Call(c, kSetPrio, {widget, prio});
    RT_LOG(RT_TAG_HLE) << "[opua] dev menu: pause row " << row << " \"" << RowName(row) << "\" built (text 0x" << std::hex << text
                       << ", widget 0x" << widget << std::dec << ")" << std::endl;
}

// Rows 7 (Cheats) and 8 (Debug), then the Up / Down ring 6 - 7 - 8 - 0.
void BuildExtraRows(const CpuContext& c, uint32_t menu) {
    BuildRow(c, menu, kCheatsRow);
    BuildRow(c, menu, kDebugRow);
    const uint32_t row0 = Memory::Read32(menu + M(0xA4)), row6 = Memory::Read32(menu + M(0xA4) + 6 * 8);
    const uint32_t row7 = Memory::Read32(menu + M(0xA4) + 8 * kCheatsRow), row8 = Memory::Read32(menu + M(0xA4) + 8 * kDebugRow);
    if (!GuestPtr(row7) || !GuestPtr(row8)) return;
    Call(c, kSetDown, {row6, row7});
    Call(c, kSetDown, {row7, row8});
    Call(c, kSetDown, {row8, row0});
    Call(c, kSetUp, {row0, row8});
    Call(c, kSetUp, {row8, row7});
    Call(c, kSetUp, {row7, row6});
}

bool HasExtraRows(uint32_t menu) {
    return menu && menu == g_bigMenu && GuestPtr(RowText(menu, kCheatsRow)) && GuestPtr(RowText(menu, kDebugRow));
}

// focused: the row ReturnToTop refocused, whose OnRowFocus tween puts the text 15 to the right (r2-0x6704).
void ShowExtraRows(const CpuContext& c, uint32_t menu, uint32_t focused) {
    for (uint32_t row : {kCheatsRow, kDebugRow}) {
        const uint32_t text = RowText(menu, row);
        PutStr(kSlotLabel, RowLabel(row));
        TextPrint(c, text, Str(kSlotLabel));
        TextWhite(c, text);
        NodePos(c, text, RowX(menu) + (focused == row ? 15.f : 0.f), RowY(menu, static_cast<int>(row)));
        Call(c, kSetScaleAlpha, {Memory::Read32(text)}, {1.0});
        NodeVisible(c, text, true);
    }
}

uint32_t PadTrig(const CpuContext& c) {
    const uint32_t base = MKW_GADDR(803E59B4);
    if (!Memory::Read32(base + 4)) return 0;
    const uint32_t obj = Memory::Read32(Memory::Read32(base));
    const uint32_t pad = GuestPtr(obj) ? Memory::Read32(obj + 0xF8) : 0;
    return GuestPtr(pad) ? Call(c, kGetTrig, {pad}) : 0;
}

// Puts the Cheats list's cursor on visible row `row` (top 0), as WindowSteleList::UpdateCursor 801350ec leaves it after
// its tweens: ListCursor (page +0x2C) visible row +0x38 / index +0x40 (and the previous ones +0x34 / +0x3C); the cursor
// node's y = the row plate's y (transform *(node + 0x58) +0x14, as 800b4f8c reads it); the focused row's text x = the
// focus x (r2-0x5CB4 = 0x8044D6CC), the others the normal x (r2-0x5CBC = 0x8044D6C4); transform dirty 80008970(t, 0x80).
void SetListRow(const CpuContext& c, uint32_t page, uint32_t row) {
    const uint32_t old = Memory::Read32(page + 0x38);
    for (uint32_t off : {0x34u, 0x38u, 0x3Cu, 0x40u}) Memory::Write32(page + off, row);
    auto transform = [](uint32_t handle) -> uint32_t {
        const uint32_t node = GuestPtr(handle) ? Memory::Read32(handle) : 0;
        return GuestPtr(node) ? Memory::Read32(node + 0x58) : 0;
    };
    const uint32_t plate = transform(Memory::Read32(page + 0x4C + 8 * row));
    const uint32_t cursor = transform(Memory::Read32(page + 0x2C));
    if (GuestPtr(plate) && GuestPtr(cursor)) {
        Memory::Write32(cursor + 0x14, Memory::Read32(plate + 0x14));
        Call(c, MKW_GADDR(80008970), {cursor, 0x80});
    }
    for (uint32_t r : {old, row}) {
        if (r >= 6) continue;
        const uint32_t t = transform(Memory::Read32(page + 0x50 + 8 * r));
        if (!GuestPtr(t)) continue;
        Memory::Write32(t + 0x10, Memory::Read32(r == row ? MKW_GADDR(8044D6CC) : MKW_GADDR(8044D6C4)));
        Call(c, MKW_GADDR(80008970), {t, 0x80});
    }
}
std::vector<uint32_t> g_returnRows;  // per nested level: the Cheats list row that opened it

void Refresh(const CpuContext& c) {
    FillTable(c);
    Call(c, kSteleRefresh, {g_page});
    // The title (the chosen row's text) names the level.
    if (HasExtraRows(g_bigMenu)) TextPrint(c, RowText(g_bigMenu, g_openRow), Str(kSlotTitle));
}

// The Cheats (row 7) or Debug (row 8) list (a WindowSteleList) at its top level, with that row already decided and the
// map panel hidden.
void CreateCheatsPage(const CpuContext& c, uint32_t menu, uint32_t row = kCheatsRow) {
    g_stack.clear();
    g_returnRows.clear();
    g_openRow = row;
    g_stack.push_back(row == kDebugRow ? OpuaDev::DebugPage() : OpuaDev::CheatsPage());
    FillTable(c);
    g_savedTable = Memory::Read32(kSteleTablePtr);
    Memory::Write32(kSteleTablePtr, kTable);
    const uint32_t mem = Call(c, kAlloc, {0x84, MKW_GADDR(803557B6), MKW_GADDR(80363D27), 0x222});  // as SteleListMenuSelectFunc
    if (!GuestPtr(mem)) { Memory::Write32(kSteleTablePtr, g_savedTable); return; }
    g_pageBuilding = true;
    const uint32_t page = Call(c, kSteleConstruct, {mem});
    g_pageBuilding = false;
    g_page = page;
    Memory::Write32(menu + M(0x44), page);
    Memory::Write32(page + 0x80, kSteleClosed);
    Memory::Write32(page + 0x7C, menu);
    Memory::Write32(menu + M(0x24), row);
    RT_LOG(RT_TAG_HLE) << "[opua] dev menu: " << RowName(row) << " page opened (0x" << std::hex << page << std::dec << ")" << std::endl;
}

void OpenPage(const CpuContext& c, uint32_t menu, uint32_t row) {
    Call(c, kOnRowDecided, {menu, row, 1});
    const uint32_t map = Memory::Read32(Memory::Read32(Memory::Read32(menu + M(0x30)) + 4));
    if (GuestPtr(map)) Call(c, VFunc(map, 0xE4), {map, 0});
    CreateCheatsPage(c, menu, row);
    Call(c, kPlaySe, {0x30000A1B});
}

// --- Cheats > Items: the game's item grid ---------------------------------------------------------------------------
// The pause Convert Pts page (WindowMenuItem 800d2fa8, kind 0 = "ItemBag", mode 1) built on a fake ItemBag that holds
// one page of 35 item ids (5 rows x 7, the real bag's size; the grid cannot scroll past the rows it is built with):
//   NamedObject::Find 8002d73c   "ItemBag" is the fake bag while the page is constructed.
//   grid +0x10C = 0              no extra buttons (Shift Arrange, X Drop work on the bag); grid +0x114 = 0: Left /
//                                Right wrap in the row instead of moving to the tool pallet, which is hidden.
//   grid input 800e5fa4          the cursor wrapping from the last row to the first is the next page, and back.
//   ItemHandle::IsConvertible 8003d988 = 1, ItemState::IsSeen 8003fc54 = 1 and MarkSeen 8003fc78 skipped while the
//                                page lives: every item can be picked, no New! badges, browsing marks nothing seen.
//   A = OnGridSelectConvert 800d7f94 -> OpenConvertCount 800d82c8: its max (80119ed4, the orb points room) is 99 and
//                                the WindowNumSelect 800cc340 caption "Add how many?". 800cfc4c (the "cannot
//                                convert" badge test of the grid's Refresh) is 0. A in the count skips "Is this OK?" (OpuaDev_NumSelectUpdate).
//   OnConvertCountDecide 800d85b8(count, wmi): run as a cancel (count 0: the grid takes input again), then
//                                GrantItemById(id, count) (dev_pages.cpp) for the slot +0x7C of the fake bag.
//   B = the page's close callback (800d3af0 sets +0x10 / +0xC): OpuaDev_ItemsClosed, a native at the slot 0x80003FF0
//                                (below the first MAP entry; projects/opua/native_entries.tsv): close the page
//                                (800da820) and reopen the Cheats list.
//   + closes the menu as on the Item page (WindowPauseMenu::Update state 0, page at +0x38).
const uint32_t kWmiConstruct = MKW_GADDR(800D2FA8), kWmiSetClose = MKW_GADDR(800D3AF0), kWmiClose = MKW_GADDR(800DA820),
                   kSteleDestruct = MKW_GADDR(80134728), kNamedFind = MKW_GADDR(8002D73C), kGridRefresh = MKW_GADDR(800E5A54),
                   kGridSetCursor = MKW_GADDR(800E6254), kItemsClosedCb = 0x80003FF0;
constexpr uint32_t kPageSlots = 35, kBagSize = 0x18 + kPageSlots * 0x10;
uint32_t g_itemsWmi = 0;          // the Items grid page (a WindowMenuItem), 0 when closed
uint32_t g_fakeBag = 0;           // the fake ItemBag (never freed: the page fades out after its close)
bool g_buildingItems = false;     // WindowMenuItem::Construct for the Items page is running
bool g_inOpenCount = false;       // OpenConvertCount on the Items page is running
uint32_t g_itemsPageNo = 0;
std::vector<uint32_t> g_itemIds;

uint32_t ItemsPages() { return std::max<uint32_t>(1, (static_cast<uint32_t>(g_itemIds.size()) + kPageSlots - 1) / kPageSlots); }
// Each cell's count is how many the player already has (the grid prints it for stackable items). A slot needs a
// count of at least 1 (0 draws the placeholder icon and no item info), so unowned items hold 1 and their count text
// is hidden after each Refresh (HideUnownedCounts).
int g_owned[kPageSlots] = {};
void FillFakeBag(const CpuContext& c) {
    const uint32_t slots = g_fakeBag + 0x18;
    Memory::Write32(g_fakeBag + 0, kPageSlots);
    Memory::Write32(g_fakeBag + 4, kPageSlots);
    Memory::Write32(g_fakeBag + 8, slots);
    Memory::Write32(g_fakeBag + 0xC, 0);
    Memory::Write32(g_fakeBag + 0x10, 0);
    Memory::Write32(g_fakeBag + 0x14, 0);
    for (uint32_t i = 0; i < kPageSlots; ++i) {
        const uint32_t k = g_itemsPageNo * kPageSlots + i;
        const uint32_t id = k < g_itemIds.size() ? g_itemIds[k] : 0;
        Memory::Write32(slots + i * 0x10 + 0, id);
        g_owned[i] = id ? std::clamp(OpuaDev::OwnedCount(c, id), 0, 99) : 0;
        const uint32_t count = id ? static_cast<uint32_t>(std::max(g_owned[i], 1)) : 0;
        Memory::Write32(slots + i * 0x10 + 4, count << 24);  // u8 count at +4
        Memory::Write32(slots + i * 0x10 + 8, 0);
        Memory::Write32(slots + i * 0x10 + 0xC, 0);
    }
}
// The grid's cells: row arrays at grid +0x38, 0x24-byte cells, count text handle at +0x14.
void HideUnownedCounts(const CpuContext& c, uint32_t grid) {
    const uint32_t rows = Memory::Read32(grid + 0x1C), cols = Memory::Read32(grid + 0x20), arr = Memory::Read32(grid + 0x38);
    if (!GuestPtr(arr)) return;
    for (uint32_t r = 0; r < rows; ++r)
        for (uint32_t k = 0; k < cols; ++k) {
            const uint32_t i = r * cols + k;
            if (i >= kPageSlots || g_owned[i] > 0) continue;
            const uint32_t cell = Memory::Read32(arr + 4 * r) + k * 0x24;
            if (GuestPtr(cell)) NodeVisible(c, Memory::Read32(cell + 0x14), false);
        }
}
void RedrawGrid(const CpuContext& c, uint32_t grid) {
    Call(c, kGridRefresh, {grid});
    HideUnownedCounts(c, grid);
}

void ItemsTitle(const CpuContext& c) {
    if (!HasExtraRows(g_bigMenu)) return;
    PutStr(kSlotTitle, OpuaText::Pick("Items  ", u"アイテム　") + std::to_string(g_itemsPageNo + 1) + " / " + std::to_string(ItemsPages()));
    TextPrint(c, RowText(g_bigMenu, kCheatsRow), Str(kSlotTitle));
}

void OpenItemsGrid(const CpuContext& c, uint32_t menu, uint32_t page) {
    g_itemIds = OpuaDev::ValidItemIds();
    if (g_itemIds.empty()) return;
    if (!g_fakeBag) {
        g_fakeBag = Call(c, kAlloc, {kBagSize, MKW_GADDR(803557B6), MKW_GADDR(80363CBC), 0x1B8});
        if (!GuestPtr(g_fakeBag)) { g_fakeBag = 0; return; }
    }
    g_itemsPageNo = 0;
    FillFakeBag(c);
    // The Cheats list goes away, as its own B would (without ReturnToTop: row 7 stays the title).
    Call(c, kSteleDestruct, {page, 1});
    Memory::Write32(menu + M(0x44), 0);
    Memory::Write32(kSteleTablePtr, g_savedTable);
    g_page = 0;
    g_stack.clear();
    const uint32_t mem = Call(c, kAlloc, {0x2D4, MKW_GADDR(803557B6), MKW_GADDR(80363CBC), 0x1B8});  // as ItemMenuSelectFunc
    if (!GuestPtr(mem)) return;
    g_buildingItems = true;
    const uint32_t wmi = Call(c, kWmiConstruct, {mem, 0, 1, 0x7C});
    g_buildingItems = false;
    g_itemsWmi = wmi;
    Memory::Write32(menu + M(0x38), wmi);
    Memory::Write32(menu + M(0x24), 0);
    Call(c, kWmiSetClose, {wmi, kItemsClosedCb, menu});
    const uint32_t grid = Memory::Read32(wmi + 0x34);
    if (GuestPtr(grid)) {
        Memory::Write32(grid + 0x10C, 0);
        Memory::Write32(grid + 0x114, 0);
        HideUnownedCounts(c, grid);
    }
    const uint32_t equip = Memory::Read32(wmi + 0x38);  // the tool pallet panel
    if (GuestPtr(equip)) NodeVisible(c, Memory::Read32(equip + 4), false);
    const uint32_t panel = Memory::Read32(wmi + 0xA8);  // Convert Pts' orb panel
    if (GuestPtr(panel)) NodeVisible(c, panel, false);
    ItemsTitle(c);
    Call(c, kPlaySe, {0x30000A1B});
    RT_LOG(RT_TAG_HLE) << "[opua] cheats: items grid opened (0x" << std::hex << wmi << std::dec << "), " << g_itemIds.size()
                       << " items, " << ItemsPages() << " pages" << std::endl;
}

}  // namespace

// --- the pause menu ---------------------------------------------------------------------------------------------------
extern "C" void OpuaDev_Alloc(CpuContext* ctx) {
    const bool pause = ctx->gpr[5] == kPauseAllocFunc && ctx->gpr[6] == kPauseAllocLine && ctx->gpr[3] == kGameMenuSize && Enabled();
    if (pause) ctx->gpr[3] = kMenuSize;
    GuestFunctions::NextTranslation(kAlloc)(ctx);
    if (pause) {
        g_bigMenu = ctx->gpr[3];
        if (GuestPtr(g_bigMenu)) for (uint32_t k = kGameMenuSize; k < kMenuSize; k += 4) Memory::Write32(g_bigMenu + k, 0);
    }
}
REGISTER_NATIVE_WRAPPER_AS(0x80215208, OpuaDev_Alloc, "OpuaDev_Alloc");

extern "C" void OpuaDev_BuildRows(CpuContext* ctx) {
    const uint32_t menu = ctx->gpr[3];
    const CpuContext c = *ctx;
    const bool big = menu == g_bigMenu && Enabled();
    if (big) { WriteF(kPitchAddr, kPitch); for (uint32_t k = kGameMenuSize; k < kMenuSize; k += 4) Memory::Write32(menu + k, 0); }
    // BuildRows focuses rows[*(0x8044A2A4)], which has only 7 entries.
    if (big && Memory::Read32(kCursorRow) >= 7) Memory::Write32(kCursorRow, 0);
    GuestFunctions::NextTranslation(kBuildRows)(ctx);
    if (big) {
        try { BuildExtraRows(c, menu); } catch (...) {}
        WriteF(kPitchAddr, kGamePitch);
    }
}
REGISTER_NATIVE_WRAPPER_AS(0x800E0D24, OpuaDev_BuildRows, "OpuaDev_BuildRows");

extern "C" void OpuaDev_ReturnToTop(CpuContext* ctx) {  // (menu, oldState)
    const uint32_t menu = ctx->gpr[3], row = ctx->gpr[4];
    const CpuContext c = *ctx;
    const bool big = HasExtraRows(menu);
    if (big) WriteF(kPitchAddr, kPitch);
    GuestFunctions::NextTranslation(kReturnToTop)(ctx);
    if (big) {
        WriteF(kPitchAddr, kGamePitch);
        try { ShowExtraRows(c, menu, row); } catch (...) {}
    }
}
REGISTER_NATIVE_WRAPPER_AS(0x800E07DC, OpuaDev_ReturnToTop, "OpuaDev_ReturnToTop");

extern "C" void OpuaDev_OnRowDecided(CpuContext* ctx) {  // (menu, row, lock)
    const uint32_t menu = ctx->gpr[3], row = ctx->gpr[4];
    const CpuContext c = *ctx;
    GuestFunctions::NextTranslation(kOnRowDecided)(ctx);
    if (HasExtraRows(menu)) {
        try {
            for (uint32_t r : {kCheatsRow, kDebugRow}) if (r != row) NodeVisible(c, RowText(menu, r), false);
        } catch (...) {}
    }
}
REGISTER_NATIVE_WRAPPER_AS(0x800E05DC, OpuaDev_OnRowDecided, "OpuaDev_OnRowDecided");

extern "C" void OpuaDev_Close(CpuContext* ctx) {
    const uint32_t menu = ctx->gpr[3];
    const CpuContext c = *ctx;
    GuestFunctions::NextTranslation(kClose)(ctx);
    if (HasExtraRows(menu)) { try { for (uint32_t r : {kCheatsRow, kDebugRow}) NodeVisible(c, RowText(menu, r), false); } catch (...) {} }
}
REGISTER_NATIVE_WRAPPER_AS(0x800E32E0, OpuaDev_Close, "OpuaDev_Close");

extern "C" void OpuaDev_DestroyRows(CpuContext* ctx) {
    const uint32_t menu = ctx->gpr[3];
    const CpuContext c = *ctx;
    GuestFunctions::NextTranslation(kDestroyRows)(ctx);
    if (menu && menu == g_bigMenu) {
        try {
            for (uint32_t row : {kCheatsRow, kDebugRow}) {
                const uint32_t at = menu + M(0xA0) + 8 * row;
                const uint32_t text = Memory::Read32(at), widget = Memory::Read32(at + 4);
                if (GuestPtr(text)) { Call(c, VFunc(text, 0xC), {text}); Memory::Write32(at, 0); }
                if (GuestPtr(widget)) {
                    const uint32_t w = Memory::Read32(widget);
                    if (GuestPtr(w)) { Memory::Write32(w + 0xEC, 0); Memory::Write32(w + 0xF0, 0); }
                    Call(c, VFunc(widget, 0xC), {widget});
                    Memory::Write32(at + 4, 0);
                }
            }
        } catch (...) {}
        g_bigMenu = 0;
    }
}
REGISTER_NATIVE_WRAPPER_AS(0x800E14D4, OpuaDev_DestroyRows, "OpuaDev_DestroyRows");

extern "C" void OpuaDev_TreasureSelect(CpuContext* ctx) {  // decide callback (widget handle)
    const uint32_t widget = ctx->gpr[3];
    const uint32_t w = GuestPtr(widget) ? Memory::Read32(widget) : 0;
    const uint32_t row = GuestPtr(w) ? Memory::Read32(w + 0x134) : 0;
    if (row == kCheatsRow || row == kDebugRow) {
        const uint32_t menu = Memory::Read32(w + 0x10);
        if (HasExtraRows(menu)) { try { OpenPage(*ctx, menu, row); } catch (...) {} return; }
    }
    GuestFunctions::NextTranslation(kTreasureSelect)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x800E0524, OpuaDev_TreasureSelect, "OpuaDev_TreasureSelect");

extern "C" void OpuaDev_PauseUpdate(CpuContext* ctx) {
    const uint32_t menu = ctx->gpr[3];
    const uint32_t state = Memory::Read32(menu + M(0x24));
    const bool cheats = g_page && menu == g_bigMenu && (state == kCheatsRow || state == kDebugRow);
    if (cheats) Memory::Write32(menu + M(0x24), 5);  // a page is open: + closes it, B is the page's
    GuestFunctions::NextTranslation(kPauseUpdate)(ctx);
    if (g_itemsWmi && menu == g_bigMenu && !Memory::Read32(menu + M(0x38))) g_itemsWmi = 0;  // + closed the Items grid
    if (cheats) {
        if (Memory::Read32(menu + M(0x24)) == 5) Memory::Write32(menu + M(0x24), state);
        if (!Memory::Read32(menu + M(0x44))) { Memory::Write32(kSteleTablePtr, g_savedTable); g_page = 0; }  // + closed it all
    }
}
REGISTER_NATIVE_WRAPPER_AS(0x800DFDCC, OpuaDev_PauseUpdate, "OpuaDev_PauseUpdate");

extern "C" void OpuaDev_SteleClosed(CpuContext* ctx) {  // OnSteleListPageClosed(menu)
    const uint32_t menu = ctx->gpr[3];
    const bool ours = g_page && menu == g_bigMenu && Memory::Read32(menu + M(0x44)) == g_page;
    GuestFunctions::NextTranslation(kSteleClosed)(ctx);
    if (ours) {
        Memory::Write32(kSteleTablePtr, g_savedTable);
        g_page = 0;
        g_stack.clear();
        RT_LOG(RT_TAG_HLE) << "[opua] cheats: page closed" << std::endl;
    }
}
REGISTER_NATIVE_WRAPPER_AS(0x800E2E84, OpuaDev_SteleClosed, "OpuaDev_SteleClosed");

// --- the Cheats page --------------------------------------------------------------------------------------------------
extern "C" void OpuaDev_SteleUpdate(CpuContext* ctx) {
    const uint32_t page = ctx->gpr[3];
    if (!g_page || page != g_page || g_stack.empty()) { GuestFunctions::NextTranslation(kSteleUpdate)(ctx); return; }
    const CpuContext c = *ctx;
    uint32_t trig = 0;
    try { trig = PadTrig(c); } catch (...) {}
    bool handled = false;
    if (trig & 0x10) {  // A
        const uint32_t index = Memory::Read32(page + 0x40);
        if (index < g_rows.size()) {
            OpuaDev::Row r = g_rows[index];
            if (r.grid) {
                const uint32_t menu = Memory::Read32(page + 0x7C);
                try { OpenItemsGrid(c, menu, page); } catch (...) {}
                return;  // the page is gone
            }
            if (r.open) {
                g_stack.push_back(r.open());
                g_returnRows.push_back(index);
                SetListRow(c, page, 0);
            } else if (r.toggle) {
                r.toggle(c);
            }
            try { Refresh(c); } catch (...) {}
            Call(c, kPlaySe, {0x30000A1B});
            handled = true;
        }
    }
    if ((trig & 0xC) && !handled && g_stack.back()->leftRight) {  // Left 0x8 / Right 0x4
        g_stack.back()->leftRight((trig & 0x4) ? 1 : -1);
        try { Refresh(c); } catch (...) {}
        Call(c, kPlaySe, {0x30000A1B});
        handled = true;
    }
    const bool nested = g_stack.size() > 1;
    const uint32_t closeFn = Memory::Read32(page + 0x80);
    if (nested) Memory::Write32(page + 0x80, 0);  // the page's own B would close it
    GuestFunctions::NextTranslation(kSteleUpdate)(ctx);
    if (nested && g_page == page) {
        Memory::Write32(page + 0x80, closeFn);
        if ((trig & 0x20) && !handled) {  // B: back to Cheats
            g_stack.pop_back();
            const uint32_t back = g_returnRows.empty() ? 0 : g_returnRows.back();
            if (!g_returnRows.empty()) g_returnRows.pop_back();
            try { Refresh(c); SetListRow(c, page, back); } catch (...) {}
            Call(c, kPlaySe, {0x30000A20});
        }
    }
}
REGISTER_NATIVE_WRAPPER_AS(0x801347C8, OpuaDev_SteleUpdate, "OpuaDev_SteleUpdate");

// --- Cheats > Items wrappers --------------------------------------------------------------------------------------
extern "C" void OpuaDev_ItemsClosed(CpuContext* ctx) {  // the Items page's close callback (menu)
    const uint32_t menu = ctx->gpr[3];
    const CpuContext c = *ctx;
    const uint32_t wmi = Memory::Read32(menu + M(0x38));
    try {
        if (GuestPtr(wmi)) Call(c, kWmiClose, {wmi, 1, 0, 0});
        Memory::Write32(menu + M(0x38), 0);
        g_itemsWmi = 0;
        CreateCheatsPage(c, menu);
        Refresh(c);
        for (uint32_t i = 0; i < g_rows.size(); ++i) if (g_rows[i].grid && g_page) { SetListRow(c, g_page, i); break; }
        Call(c, kPlaySe, {0x30000A20});
    } catch (...) {}
    RT_LOG(RT_TAG_HLE) << "[opua] cheats: items grid closed" << std::endl;
}
REGISTER_NATIVE_FUNCTION_AS(0x80003FF0, OpuaDev_ItemsClosed, "OpuaDev_ItemsClosed");

extern "C" void OpuaDev_NamedFind(CpuContext* ctx) {  // NamedObject::Find(name)
    if (g_buildingItems && g_fakeBag) {
        const uint32_t name = ctx->gpr[3];
        static const char kBag[] = "ItemBag";
        bool same = true;
        for (uint32_t i = 0; i < sizeof(kBag); ++i) if (Memory::Read8(name + i) != static_cast<uint8_t>(kBag[i])) { same = false; break; }
        if (same) { ctx->gpr[3] = g_fakeBag; return; }
    }
    GuestFunctions::NextTranslation(kNamedFind)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x8002D73C, OpuaDev_NamedFind, "OpuaDev_NamedFind");

extern "C" void OpuaDev_GridInput(CpuContext* ctx) {  // the grid's cursor input (grid)
    const uint32_t grid = ctx->gpr[3];
    const bool ours = g_itemsWmi && grid == Memory::Read32(g_itemsWmi + 0x34);
    const uint32_t rows = ours ? Memory::Read32(grid + 0x1C) : 0;
    const uint32_t row0 = ours ? Memory::Read32(grid + 0x44) : 0;
    const CpuContext c = *ctx;
    GuestFunctions::NextTranslation(MKW_GADDR(800E5FA4))(ctx);
    if (!ours || rows < 2) return;
    const uint32_t row1 = Memory::Read32(grid + 0x44);
    int step = 0;
    if (row0 == rows - 1 && row1 == 0) step = 1;
    else if (row0 == 0 && row1 == rows - 1) step = -1;
    if (!step) return;
    const uint32_t n = ItemsPages();
    g_itemsPageNo = (g_itemsPageNo + n + static_cast<uint32_t>(step)) % n;
    try {
        FillFakeBag(c);
        Call(c, kGridSetCursor, {grid, Memory::Read32(grid + 0x40), row1, 1});
        RedrawGrid(c, grid);
        ItemsTitle(c);
    } catch (...) {}
}
REGISTER_NATIVE_WRAPPER_AS(0x800E5FA4, OpuaDev_GridInput, "OpuaDev_GridInput");

extern "C" void OpuaDev_IsConvertible(CpuContext* ctx) {
    if (g_itemsWmi) { ctx->gpr[3] = 1; return; }
    GuestFunctions::NextTranslation(MKW_GADDR(8003D988))(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x8003D988, OpuaDev_IsConvertible, "OpuaDev_IsConvertible");

// WindowItemGrid::Refresh 800e5a54(grid): it also runs after cursor moves and when the count window closes, and it
// shows every stackable cell's count: the unowned items' counts are hidden again after each run.
extern "C" void OpuaDev_GridRefresh(CpuContext* ctx) {
    const uint32_t grid = ctx->gpr[3];
    const CpuContext c = *ctx;
    GuestFunctions::NextTranslation(kGridRefresh)(ctx);
    if (g_itemsWmi && grid == Memory::Read32(g_itemsWmi + 0x34)) { try { HideUnownedCounts(c, grid); } catch (...) {} }
}
REGISTER_NATIVE_WRAPPER_AS(0x800E5A54, OpuaDev_GridRefresh, "OpuaDev_GridRefresh");

extern "C" void OpuaDev_NoConvertBadge(CpuContext* ctx) {  // the grid's "cannot convert" badge test (id)
    if (g_itemsWmi || g_buildingItems) { ctx->gpr[3] = 0; return; }
    GuestFunctions::NextTranslation(MKW_GADDR(800CFC4C))(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x800CFC4C, OpuaDev_NoConvertBadge, "OpuaDev_NoConvertBadge");

extern "C" void OpuaDev_IsSeen(CpuContext* ctx) {
    if (g_itemsWmi || g_buildingItems) { ctx->gpr[3] = 1; return; }
    GuestFunctions::NextTranslation(MKW_GADDR(8003FC54))(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x8003FC54, OpuaDev_IsSeen, "OpuaDev_IsSeen");

extern "C" void OpuaDev_MarkSeen(CpuContext* ctx) {
    if (g_itemsWmi || g_buildingItems) return;
    GuestFunctions::NextTranslation(MKW_GADDR(8003FC78))(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x8003FC78, OpuaDev_MarkSeen, "OpuaDev_MarkSeen");

extern "C" void OpuaDev_OpenConvertCount(CpuContext* ctx) {  // (wmi, bag, slot)
    const bool ours = g_itemsWmi && ctx->gpr[3] == g_itemsWmi;
    if (ours) { PutStr(kSlotCaption, OpuaText::Pick("Add how many?", u"いくつ追加しますか？")); g_inOpenCount = true; }
    GuestFunctions::NextTranslation(MKW_GADDR(800D82C8))(ctx);
    g_inOpenCount = false;
}
REGISTER_NATIVE_WRAPPER_AS(0x800D82C8, OpuaDev_OpenConvertCount, "OpuaDev_OpenConvertCount");

extern "C" void OpuaDev_ConvertRoom(CpuContext* ctx) {  // how many of the item fit in the orb (the count's max)
    if (g_inOpenCount) { ctx->gpr[3] = 99; return; }
    GuestFunctions::NextTranslation(MKW_GADDR(80119ED4))(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x80119ED4, OpuaDev_ConvertRoom, "OpuaDev_ConvertRoom");

extern "C" void OpuaDev_NumSelectConstruct(CpuContext* ctx) {  // (this, pos, size, max, min, cb, ctx, caption, prio)
    if (g_inOpenCount) { ctx->gpr[10] = Str(kSlotCaption); ctx->gpr[6] = 99; }  // the "/99" it prints
    GuestFunctions::NextTranslation(MKW_GADDR(800CC340))(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x800CC340, OpuaDev_NumSelectConstruct, "OpuaDev_NumSelectConstruct");

// WindowNumberSelect::Update 800ccb00(ns): A on a count above 0 opens "Is this OK?" (WindowChoices 800ca294, Yes =
// 800cd3d0 choice 0: destroy 800cd5d0, then decide(value, ctx)). The Items count skips the question, as the
// Unlimited Cruise Items page does: A destroys the window and calls the decide callback at once.
extern "C" void OpuaDev_NumSelectUpdate(CpuContext* ctx) {
    const uint32_t ns = ctx->gpr[3];
    if (g_itemsWmi && Memory::Read32(ns + 0x44) == g_itemsWmi && Memory::Read32(ns + 0x48) == MKW_GADDR(800D85B8)) {
        const CpuContext c = *ctx;
        const uint32_t pad = Call(c, MKW_GADDR(8003ADD4), {0});
        const uint32_t trig = GuestPtr(pad) ? Call(c, kGetTrig, {pad}) : 0;
        const int32_t value = static_cast<int32_t>(Memory::Read32(ns + 0x10));
        if ((trig & 0x10) && value > 0) {
            Call(c, MKW_GADDR(800CD5D0), {ns});
            Call(c, kPlaySe, {0x30000A1B});
            Call(c, MKW_GADDR(800D85B8), {static_cast<uint32_t>(value), g_itemsWmi});
            return;
        }
    }
    GuestFunctions::NextTranslation(MKW_GADDR(800CCB00))(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x800CCB00, OpuaDev_NumSelectUpdate, "OpuaDev_NumSelectUpdate");

extern "C" void OpuaDev_ConvertDecide(CpuContext* ctx) {  // OnConvertCountDecide(count, wmi)
    const uint32_t wmi = ctx->gpr[4];
    if (!g_itemsWmi || wmi != g_itemsWmi) { GuestFunctions::NextTranslation(MKW_GADDR(800D85B8))(ctx); return; }
    const int n = static_cast<int>(ctx->gpr[3]);
    const uint32_t bag = Memory::Read32(wmi + 0x78), slot = Memory::Read32(wmi + 0x7C);
    const uint32_t id = (bag == g_fakeBag && slot < kPageSlots) ? Memory::Read32(g_fakeBag + 0x18 + slot * 0x10) : 0;
    const CpuContext c = *ctx;
    ctx->gpr[3] = 0;  // the cancel path: the grid takes input again, nothing is converted
    GuestFunctions::NextTranslation(MKW_GADDR(800D85B8))(ctx);
    if (n > 0 && id) {
        try {
            OpuaDev::GrantItemById(c, id, n);
            FillFakeBag(c);
            RedrawGrid(c, Memory::Read32(wmi + 0x34));
        } catch (...) {}
    }
}
REGISTER_NATIVE_WRAPPER_AS(0x800D85B8, OpuaDev_ConvertDecide, "OpuaDev_ConvertDecide");

// Project::GetStr(id): our ids name the rows' strings while the page lives.
extern "C" void OpuaDev_GetStr(CpuContext* ctx) {
    const uint32_t id = ctx->gpr[3];
    if ((g_page || g_pageBuilding) && id >= kIdBase && id < kIdBase + 2 * kMaxRows) {
        const uint32_t row = (id - kIdBase) / 2;
        const bool desc = (id - kIdBase) & 1;
        const std::string s = row < g_rows.size() ? (desc ? g_rows[row].desc : g_names[row]) : std::string();
        ctx->gpr[3] = RingStr(s);
        return;
    }
    GuestFunctions::NextTranslation(kGetStr)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x80043C6C, OpuaDev_GetStr, "OpuaDev_GetStr");
