// Pause menu Cheats pages for OPUA (not in the game; ported from the Unlimited Cruise recompilations' dev_pages): the
// Cheats list (General, Items), the General switches and the Items list, and the Debug list (AI: ai_view.cpp). dev_menu.cpp shows each Page in the pause menu; dev_pages.cpp says
// what the rows are and what A does. OPUA's text is 8-bit ASCII, so the strings are std::string.
#pragma once

#include "abi_bridge.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace OpuaDev {

struct Page;

struct Row {
    std::string label, value, desc;
    uint32_t rgb = 0;                                       // value colour (0xRRGGBB), 0 = the text style's own
    std::function<void(const CpuContext&)> toggle;          // A: change something; the rows refresh
    std::function<std::shared_ptr<Page>()> open;            // A: open a nested list
    bool grid = false;                                      // A: open the Items grid (dev_menu.cpp)
};

struct Page {
    std::string title, help;
    std::function<std::vector<Row>(const CpuContext&)> rows;
    std::function<std::string()> titleNow;                  // when set, the title (shown each refresh) comes from here
    std::function<void(int)> leftRight;                     // when set, Left (-1) / Right (+1) call it; the rows refresh
};

// The lists the pause menu's Cheats and Debug entries open.
std::shared_ptr<Page> CheatsPage();
std::shared_ptr<Page> DebugPage();

// Cheats > Items: the item ids the grid lists (1..222 in RIPEAF) and the grant (GrantItemById 800186e4, no popup).
std::vector<uint32_t> ValidItemIds();
void GrantItemById(const CpuContext& c, uint32_t id, int n);
int OwnedCount(const CpuContext& c, uint32_t id);  // ItemState::CountItem 8003fa50: all three bags

// Per frame on the game thread (KPADRead): the switches that hold state every frame (Freeze Enemies, the HP / SP
// floors where the game has no single write to refuse).
void Tick();

// The switches, for the wrappers in dev_pages.cpp and other modules.
bool InfiniteHp();
bool InfiniteSp();
bool AlwaysBreakShot();
bool NoKnockdown();
bool FreezeEnemies();
bool InstantLevelUp();

}  // namespace OpuaDev
