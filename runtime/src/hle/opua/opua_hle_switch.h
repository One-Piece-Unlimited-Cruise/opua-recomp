// Switches for the OPUA engine HLE modules in hle/opua/ (coroutine, gx_opua, sound_opua, wpad_info_opua, milestones).
//
// Every ported module is on by default. The environment variable OPUA_HLE_<MODULE>=0 turns one off for a run:
//   OPUA_HLE_COROUTINE=0    the engine fiber switch 8027BEE8 runs translated (it cannot work translated: test only)
//   OPUA_HLE_GX_DRAWDONE=0  GXSetDrawDone 801A4778 runs translated (the frame loop then spins forever on 80449BFF)
//   OPUA_HLE_SOUND_TRACE=0  no wrapper on the sound start 80046874
//   OPUA_HLE_WPAD_INFO=0    WPADGetInfoAsync 802CB864 runs translated
//   OPUA_HLE_STATUS=0       no once-per-second "[opua] status" line (milestone lines stay)
// The registrations use the REGISTER_NATIVE_*_AS forms, which keep the base translation of the address (the
// translator only drops it for PPC_NATIVE_OVERRIDE / REGISTER_NATIVE_FUNCTION), so a switched-off native calls
// GuestFunctions::BaseTranslation / NextTranslation and the game's own code runs.
#pragma once

#include <cstdlib>

inline bool OpuaHleEnabled(const char* envName) {
    const char* v = std::getenv(envName);
    return !(v && v[0] == '0');
}
