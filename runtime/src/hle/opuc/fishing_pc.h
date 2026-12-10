// PC fishing for OPUA (ported from the Unlimited Cruise 2 recompilation's fishing_pc, itself from the UC1 Play tab's
// play/fishing.js "Simple input"; not in the game): the controls the virtual Wii Remote (wiimote_opuc.cpp) sends while
// the player fishes. The PlayGuide pictures that show these controls are drawn by pc_pictures.cpp (pcart_gen specs).
#pragma once

#include "fishing_motion.h"

#include <vector>

namespace OpucFishing {

// The keyboard / mouse state of one 60 Hz frame (the Play tab's Fishing key group, default keys).
struct PadIn {
    bool cast = false;      // left mouse / J (any key that sends A): cast (hold: power, release: throw) / reel (hold)
    bool hookEdge = false;  // right mouse / L pressed (a shake): hook
    bool quitEdge = false;  // Space / Backspace pressed (B): reel in / stop fishing
    float sx = 0, sy = 0;   // the move keys (A / D lean, W raise) as the stick
};

// What the remote sends instead while fishing owns the controls.
struct PadOut {
    bool active = false;  // fishing owns the controls this frame
    bool A = false;       // the A button as the game should read it
    bool B = false;       // a B press (reel the line in)
    bool right = false;   // a D-pad Right press (put the rod away)
};

// True while the player fishes (the fishing update ran within the last frames): wiimote_opuc.cpp then reads the keys
// as field keys (RMB hooks, Space reels in) although the fishing camera (mode 4) is not the field camera.
bool Active();

// Called once per KPADRead on the game thread. Fills `samples` (oldest first) with n accelerometer samples while
// fishing; returns out.active.
bool Frame(const PadIn& in, int n, std::vector<V3>& samples, PadOut& out);

}  // namespace OpucFishing
