// OPUA-only GX HLE: SDK GX paths the engine depends on that upstream (MKWii) never exercised.
#include "hle_stubs.h"
#include "abi_bridge.h"
#include "guest_function_imports.h"
#include "memory.h"
#include "ppc_runtime.h"
#include "runtime_log.h"
#include "gx_worker.h"
#include "hle/opua/guest_call.h"
#include "hle/opua/opua_hle_switch.h"

#include <dolphin/gx/GXManage.h>

extern "C" void OS_HLE_YieldToReadyPeers(CpuContext* ctx);

namespace {
const uint32_t kGxSetDrawDoneAddr = MKW_GADDR(801A4778);       /*uc2:802A0DF8*/
// GXSetDrawDone clears this byte (stb at 801A47EC) and GXFinishInterruptHandler 801A4A34 sets it (801A4A60):
// r13-0x6130. Same global as gx_internal.h kGxDrawDoneFlagAddr (MKWii 803867D8), kept here so this module does not
// depend on the GX rebind batch.
const uint32_t kGxDrawDoneFlagOpua = MKW_GADDR(8044A910);
// GXSetDrawDoneCallback (801A49F0) stores the callback here (stw r30 at 801A4A10): r13-0x612C. /*uc2:806981C4*/
const uint32_t kGxDrawDoneCallbackAddr = MKW_GADDR(8044A914);
// GXFinishInterruptHandler ends with OSWakeupThread(8018D49C) on the PE thread queue r13-0x6138 (801A4A98-801A4A9C).
// OPUA has no GXWaitDrawDone, so nothing sleeps there; the wake is kept so the HLE does what the handler does.
const uint32_t kOsWakeupThreadAddr = MKW_GADDR(8018D49C);
const uint32_t kGxPeQueueAddr = MKW_GADDR(8044A908);
}

// GXSetDrawDone (801A4778): the SDK writes BP 0x45000002, flushes the FIFO, clears the draw-done flag and returns;
// the GPU's PE "finish" interrupt later runs GXFinishInterruptHandler (801A4A34), which sets the flag, calls the
// draw-done callback and wakes the PE thread queue (r13-0x6138). OPUA's frame loop depends on that callback:
// the ALSystemGC graphics init 802866B0 registers 80286638 (bl GXSetDrawDoneCallback at 80286E1C), which calls
// VISetNextFrameBuffer(r13-0x6328) / VISetBlack(0) / VIFlush, swaps the XFB pointers and sets the byte r13-0x6E41
// (0x80449BFF, initial value 1) that the frame loop 80287298 busy-waits on at 802872F8 (lbz/cmpwi/beq, no sleep)
// before it clears it and draws the next frame; that frame ends with GXSetDrawDone at 80287484. No PE interrupt is
// emulated, so the HLE drains the GX work (aurora GXDrawDone) and runs what the interrupt would, synchronously.
// OPUA has no GXDrawDone, GXWaitDrawDone or GXSetDrawSync (GX/VI rebind batch). Other GXSetDrawDone callers:
// 80042130 (800422D8) and 8027B7DC (8027BDE4).
// Switch: OPUA_HLE_GX_DRAWDONE=0 runs the translated GXSetDrawDone (opua_hle_switch.h).
extern "C" void GXSetDrawDone_OPUA(CpuContext* ctx) {
    static const bool enabled = OpuaHleEnabled("OPUA_HLE_GX_DRAWDONE");
    if (!enabled) {
        GuestFunctions::BaseTranslation(kGxSetDrawDoneAddr)(ctx);
        return;
    }
    GX_SYNC_INLINE();
    try { Memory::Write8(kGxDrawDoneFlagOpua, 0); } catch (...) {}
    GXDrawDone();
    try { Memory::Write8(kGxDrawDoneFlagOpua, 1); } catch (...) {}  // what GXFinishInterruptHandler sets
    uint32_t callback = 0;
    try { callback = Memory::Read32(kGxDrawDoneCallbackAddr); } catch (...) {}
    if (callback != 0) {
        InvokeIndirectCpu(callback, ctx);
    }
    OpuaGuest::Call(*ctx, kOsWakeupThreadAddr, {kGxPeQueueAddr});
    // Once-per-frame preemption point (see OS_HLE_YieldToReadyPeers). OPUA's main thread busy-waits for draw done in
    // ALSystem_RunFrame (80287298, spin at 802872F8) and, on the loading screen, never blocks; its ALStream worker
    // (an ALThreadGC OSThread of the same priority 16, waiting on the semaphore FetchDecodeAllAsync 802602ec signals)
    // then never ran, and a new game stayed at NOW LOADING. OPUA_HLE_FRAME_YIELD=0 turns it off.
    static const bool frameYield = OpuaHleEnabled("OPUA_HLE_FRAME_YIELD");
    if (frameYield) {
        OS_HLE_YieldToReadyPeers(ctx);
    }
}
REGISTER_NATIVE_REPLACEMENT_AS(0x801A4778, GXSetDrawDone_OPUA, "GXSetDrawDone_OPUA");
