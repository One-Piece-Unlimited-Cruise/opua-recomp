// Enemy AI view for OPUA (not in the game; ported from the Unlimited Cruise recompilations' Debug > AI, mapped onto
// RIPEAF's own enemy and boss AI, vault entities/enemy-ai): shows what each enemy's AI looks at and picks.
// World-space marks (range rings, target lines, labels) are drawn by the overlay over the game picture, projected
// with the field camera; the panels (inspector, planner, log, timeline) are ImGui windows. Switched from the pause
// menu Debug > AI, or OPUA_AI_VIEW=1.
#pragma once

#include "dev_pages.h"

#include <cstdint>
#include <memory>

namespace OpuaAiView {

struct Settings {
    bool view = false;          // master switch
    bool mobRings = true;       // a mob's AI ranges at its feet and its facing cone
    bool groupRings = true;     // an encounter group's ranges
    bool bossRings = true;      // a boss / CPU AI's ranges
    bool lines = true;          // enemy -> target lines, home markers
    bool labels = true;         // text above heads
    bool inspector = true;      // the focused mob's panel
    bool planner = true;        // the boss / CPU AI panel
    bool log = true;            // the decision log
    bool timeline = false;      // state bands over the last seconds
};

// The switches (game thread and overlay thread; plain values, read once per frame).
Settings& Get();
bool Trace();  // OPUA_TRACE_AI

// The pause menu Debug > AI list.
std::shared_ptr<OpuaDev::Page> AiPage();

// The overlay: world marks and ImGui panels, from OpuaDev_DrawOverlays.
void DrawPanels();

// After EnemyObj::TaskUpdate 8008E614 (dev_pages.cpp's wrapper): one enemy's state for this frame's snapshot.
void OnEnemy(const CpuContext& c, uint32_t enemy);

}  // namespace OpuaAiView
