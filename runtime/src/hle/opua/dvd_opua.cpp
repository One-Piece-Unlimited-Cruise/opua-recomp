// OPUA registrations for the deferred DVD read completions of hle/storage/dvd.cpp. The SDK's own functions stay
// translated; the wrappers deliver or cancel queued completions first. Addresses are this game's (projects/ MAP.txt), so they
// live here, where tools/rebind-runtime.mjs does not rewrite them.
#include "abi_bridge.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "guest_abi/cpu_context.h"

extern "C" void DVD_HLE_DrainCompletions();
extern "C" bool DVD_HLE_CancelPending(uint32_t block, uint32_t cancelCallback);

// The polls of a loader that waits without a callback: deliver what is queued, then answer.
extern "C" void OpuaDvd_GetDriveStatus(CpuContext* ctx) {
    const uint32_t block = ctx->gpr[3], lr = ctx->lr;  // a delivered callback clobbers both
    DVD_HLE_DrainCompletions();
    ctx->gpr[3] = block; ctx->lr = lr;
    GuestFunctions::NextTranslation(MKW_GADDR(801943EC))(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x801943EC, OpuaDvd_GetDriveStatus, "OpuaDvd_GetDriveStatus");

extern "C" void OpuaDvd_GetCommandBlockStatus(CpuContext* ctx) {
    const uint32_t block = ctx->gpr[3], lr = ctx->lr;  // a delivered callback clobbers both
    DVD_HLE_DrainCompletions();
    ctx->gpr[3] = block; ctx->lr = lr;
    GuestFunctions::NextTranslation(MKW_GADDR(80194324))(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x80194324, OpuaDvd_GetCommandBlockStatus, "OpuaDvd_GetCommandBlockStatus");

extern "C" void OpuaDvd_Cancel(CpuContext* ctx) {
    if (DVD_HLE_CancelPending(ctx->gpr[3], 0)) { ctx->gpr[3] = 0; return; }
    GuestFunctions::NextTranslation(MKW_GADDR(8019483C))(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x8019483C, OpuaDvd_Cancel, "OpuaDvd_Cancel");

extern "C" void OpuaDvd_CancelAsync(CpuContext* ctx) {
    if (DVD_HLE_CancelPending(ctx->gpr[3], ctx->gpr[4])) { ctx->gpr[3] = 1; return; }
    GuestFunctions::NextTranslation(MKW_GADDR(801944E8))(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x801944E8, OpuaDvd_CancelAsync, "OpuaDvd_CancelAsync");
