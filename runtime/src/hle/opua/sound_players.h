// Where this game keeps its nw4r sound players, for music_attenuation.cpp. Read in main.dol: the set-up of the player
// array and the running sound that reads the volume.
#pragma once

#include "guest_abi/guest_region.h"
#include "guest_function_imports.h"

#include <cstdint>
#include <vector>

namespace SoundPlayers {
struct Layout {
    uint32_t playerCount, playerArray; // in nw4r::snd::SoundArchivePlayer
    uint32_t playerSize, playerVolume; // nw4r::snd::SoundPlayer, float mVolume
};

// The Japanese releases link an older sound library.
inline Layout CurrentLayout() {
    if (GuestRegion::IsCanonicalRelease()) return {0x30, 0x34, 0x60, 0x28}; // 803214D0, 80315EE8
    return {0x70, 0x74, 0x48, 0x28}; // RIPJAF: 80318D5C, 8030EB98
}

// The SoundArchivePlayer objects. RIPJAF has one archive, so no separate music player.
inline std::vector<uint32_t> ArchivePlayers() {
    if (!GuestRegion::IsCanonicalRelease()) return {MKW_GADDR(803ADD94 /*opua*/)};
    return {MKW_GADDR(803ADD94 /*opua*/), MKW_GADDR(803AE018 /*opua*/)};
}
inline constexpr const char* kArchives[] = {"/sound/opa.brsar", "/sound/opa_bgm.brsar"};
} // namespace SoundPlayers
