// OPUA sound: a trace of every game sound start. The UC2 "remote speaker ready" force is not ported.
//
// Remote speaker gate in OPUA (RIPEAF main.dol). The game's sound update 80045054 (once a frame) calls WPADProbe(0):
// with no remote it clears the "remote 0 speaker ready" byte r13-0x69CC (0x8044A074); with a remote and no setup
// pending (byte r13-0x69CB, 0x8044A075) it starts nw4r RemoteSpeaker::Setup (8031B6B8) with the callback 800474CC.
// That callback clears the pending byte, stores WPADGetSpeakerVolume (802CDA0C) / scale as the remote volume
// r13-0x69C8 (0x8044A078) and, when the RemoteSpeaker reached state 4, sets the ready byte and enables the output
// (8031B828). The sound start 80046874 (r3 = id with flag bits, r8 = 1 for the Wii Remote voice) returns the
// default r13-0x7E2C without starting anything when r8 != 0 and the ready byte is 0 (800468D4-800468EC); a remote
// voice gets output line 2 only (803164F8) and the remote volume. The dispatcher 800467CC picks the voices from
// the id bits 0x18000000: neither -> one start with the caller's r8, 0x18000000 -> a remote start (r8 = 1) and a TV
// start (r8 = 0), 0x10000000 -> TV only (r8 = 0), 0x08000000 -> remote only (r8 = 1).
// So the gate never blocks a TV voice: a sound flagged for both plays its TV voice anyway, and a remote-only sound
// is silent on the TV on hardware too. UC2 forced its ready byte (uc2:80697AC0) from a wrapper on SoundSe::Update
// (uc2:801AE528) because there the gate refused the whole start, TV output included (uc2 Se::SpawnVoice
// 801AFD80 returned -2). In OPUA the same force would only start remote-line voices nobody hears, so it is dropped.
//
// OPUA_TRACE_SE=1: one log line per sound start (80046874, wrapped as uc2:801AFD80 was), with the caller, the
// remote flag and the result (the default r13-0x7E2C value for a refused start).
// Switch: OPUA_HLE_SOUND_TRACE=0 removes the wrapper's work (opua_hle_switch.h).
#include "abi_bridge.h"
#include "guest_function_imports.h"
#include "memory.h"
#include "runtime_log.h"
#include "hle/opua/opua_hle_switch.h"

#include <cstdint>
#include <cstdlib>

namespace {
const uint32_t kSoundStartAddr = MKW_GADDR(80046874);  /*uc2:801AFD80*/
}

extern "C" void OpuaSe_SoundStart(CpuContext* ctx) {
    static const bool trace = OpuaHleEnabled("OPUA_HLE_SOUND_TRACE") && std::getenv("OPUA_TRACE_SE") != nullptr;
    const uint32_t id = ctx->gpr[3], lr = ctx->lr, remote = ctx->gpr[8];
    GuestFunctions::NextTranslation(kSoundStartAddr)(ctx);
    if (trace)
        RT_LOGF(RT_TAG_HLE, "[opua] se start id %08X (sound %u)%s caller %08X -> %08X\n", id, id & 0xFFFFu,
                remote ? " +remote" : "", lr, ctx->gpr[3]);
}
REGISTER_NATIVE_WRAPPER_AS(0x80046874, OpuaSe_SoundStart, "OpuaSe_SoundStart");

// AIStopDMA (8019b91c): clears bit 15 of the AI DMA control register 0xCC005036 (lhz / sth at 8019b920 / 8019b928).
// OPUA calls it from __AXOutQuit (8019dccc) after the DSP task is cancelled (AXQuit 8019be08, shutdown path 80043e10);
// translated, the read of 0xCC005036 is a blocked MMIO access. The HLE stops the AI DMA in audio.cpp instead.
extern "C" void Audio_HLE_StopDma();
extern "C" void OpuaAi_StopDma(CpuContext* ctx) {
    (void)ctx;
    Audio_HLE_StopDma();
}
REGISTER_NATIVE_REPLACEMENT_AS(0x8019B91C, OpuaAi_StopDma, "OpuaAi_StopDma");
