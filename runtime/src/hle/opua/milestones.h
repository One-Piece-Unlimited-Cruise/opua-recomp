#pragma once
#include <atomic>
#include <cstdint>
// Prints "[opua] milestone <name>" to stderr the first time a name is reached (see milestones.cpp).
extern "C" void OpuaMilestone(const char* name);
// Counted by the GXCopyDisp HLE; reported once per second by the status thread.
extern "C" void OpuaCountCopyDisp();
// First read of each disc file (DVDReadPrio HLE).
extern "C" void OpuaTraceDvdRead(const char* path, uint32_t offset, uint32_t length);
// Per-call-site guard so hot HLEs (GXBegin) pay one relaxed load after the first call.
#define OPUA_MILESTONE(name)                                                       \
    do {                                                                           \
        static std::atomic<bool> opuaMilestoneSeen{false};                          \
        if (!opuaMilestoneSeen.load(std::memory_order_relaxed) &&                   \
            !opuaMilestoneSeen.exchange(true)) {                                    \
            OpuaMilestone(name);                                                   \
        }                                                                          \
    } while (0)
