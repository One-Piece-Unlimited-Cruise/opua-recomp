// OPUA virtual Wii Remote: WPADGetInfoAsync always answers "full battery".
//
// WPADGetInfoAsync(chan, WPADInfo* info, WPADCallback cb) is 802CB864 in RIPEAF (WPAD build May 17 2007): it sets the
// busy byte +0x98C and the callback +0x988 of the channel's control block (table 803EADF0), queues output report
// 0x15 (status request, li r12,0x15 at 802CB8E0) with the info pointer and the completion 802CB810, which later
// calls cb(chan, result). /*uc2:802D1148*/
// Its only caller in OPUA is the HOME Menu: homebutton::Controller::getInfoAsync 8034981C (bl at 80349884, cb =
// 803498A0), reached from 8033FB7C (8033FC8C) and 80341F54 (803421E4, 8034257C) with one 0x18-byte WPADInfo per
// channel at HBM+0x15C (stride 0x18, 80341F54); the HBM reads the battery byte at info+0x14 (80341B44, lbz
// 0x170(r28)). Unlike UC2 (uc2 ALPadWii::Read 803F7520 and its low-battery badge), the game's own pad reader
// 80283228 never asks: it calls KPADRead 801C9E58 and WPADProbe 802CB554 only, and main.dol has no battery string.
// The recompilation has no remote under the translated WPAD/Bluetooth stack (channel 0 is the KPAD-level virtual
// remote of wiimote_opua.cpp), so the request cannot complete (as UC2 showed; not yet run on RIPEAF) and the HOME
// Menu would have no battery level. A PC has no
// battery: channel 0 answers at once with a full remote, as WPADProbe_OPUA reports it:
//   dpd 0, speaker 0, attach 1 (Nunchuk), lowBat 0, nearempty 0, battery 4 (four bars, the highest level),
//   led 1 (player 1), protocol 0, firmware 0.
// Channels 1-3 keep the translated WPAD (no controller there). OPUA_TRACE_INPUT=1 logs the first answered request.
// Switches: OPUA_HLE_WPAD_INFO=0 (opua_hle_switch.h) or OPUA_WPAD_INFO_PASSTHROUGH=1 leave channel 0 to the
// translated WPAD too.
// Not ported: the UC2 trace wrapper on AquaDesignerBatteryIcon::Open (uc2:801A333C); OPUA has no such badge.
#include "abi_bridge.h"
#include "guest_call.h"
#include "guest_function_imports.h"
#include "memory.h"
#include "runtime_log.h"
#include "hle/opua/opua_hle_switch.h"

#include <cstdint>
#include <chrono>
#include <cstdlib>
#include <thread>

namespace {
const uint32_t kWpadGetInfoAsync = MKW_GADDR(802CB864);  /*uc2:802D1148*/
constexpr uint32_t kWpadInfoSize = 0x18u;            // HBM keeps one per channel at stride 0x18 (80341F54)
constexpr uint8_t kBatteryFull = 4;

bool GuestPtr(uint32_t p) { return (p >= 0x80000000u && p < 0x81800000u) || (p >= 0x90000000u && p < 0x94000000u); }
} // namespace

extern "C" void OpuaWpad_GetInfoAsync(CpuContext* ctx) {
    const uint32_t chan = ctx->gpr[3], info = ctx->gpr[4], cb = ctx->gpr[5];
    static const bool passthrough = [] {
        const char* e = std::getenv("OPUA_WPAD_INFO_PASSTHROUGH");
        return (e && e[0] == '1') || !OpuaHleEnabled("OPUA_HLE_WPAD_INFO");
    }();
    if (chan != 0 || !GuestPtr(info) || passthrough) {
        GuestFunctions::NextTranslation(kWpadGetInfoAsync)(ctx);
        return;
    }
    for (uint32_t o = 0; o < kWpadInfoSize; o += 4) Memory::Write32(info + o, 0);
    Memory::Write32(info + 0x00, 0);              // dpd
    Memory::Write32(info + 0x04, 0);              // speaker
    Memory::Write32(info + 0x08, 1);              // attach: the Nunchuk
    Memory::Write32(info + 0x0C, 0);              // lowBat
    Memory::Write32(info + 0x10, 0);              // nearempty
    Memory::Write8(info + 0x14, kBatteryFull);    // battery (the HBM reads this byte)
    Memory::Write8(info + 0x15, 1);               // led: player 1
    static const bool trace = std::getenv("OPUA_TRACE_INPUT") != nullptr;
    static bool logged = false;
    if (trace && !logged) {
        logged = true;
        RT_LOG(RT_TAG_HLE) << "[opua] WPADGetInfoAsync chan 0: full battery (" << int(kBatteryFull) << ") -> 0x"
                           << std::hex << info << " lr=0x" << ctx->lr << std::dec << std::endl;
    }
    if (cb) OpuaGuest::Call(*ctx, cb, {chan, 0});   // WPAD_ERR_NONE, as the status report would deliver it
    ctx->gpr[3] = 0;                                // WPAD_ERR_NONE: request accepted
}
REGISTER_NATIVE_REPLACEMENT_AS(0x802CB864, OpuaWpad_GetInfoAsync, "OpuaWpad_GetInfoAsync");

// WUDGetStatus (802d718c, OPUA only; reached through the WPADGetStatus thunk 802ca2d4 `b 802d718c`) returns the WUD
// state byte at 0x803EEC68 (WUD block 0x803EE560 + 0x708: lis/subi + lbz at 802d71a0-802d71a8) under OSDisableInterrupts. OPUA's KPADInit
// (801ca570) spins on it right after WPAD startup 802ca270 (bl 802ca2d4 / cmpwi r3,3 / bne at 801ca5b8-801ca5c0)
// without sleeping, waiting for the Bluetooth stack to reach 3 (set up). On hardware the stack advances from IPC
// interrupts and the BTU alarm while the CPU spins; the recompilation delivers those only when the guest services
// alarms, so the loop ran forever (80 M polls/s). While the state is not 3, service alarms and let 1 ms pass, as the
// GKI_delay HLE does for BTA_Init's spin (os_init.cpp). OPUA_HLE_WUD_PUMP=0 turns it off.
namespace {
const uint32_t kWudGetStatus = MKW_GADDR(802D718C);
constexpr uint32_t kWudStateSetup = 3;
} // namespace

extern "C" void OS_HLE_ProcessAlarms(int maxToProcess);

extern "C" void OpuaWud_GetStatus(CpuContext* ctx) {
    GuestFunctions::NextTranslation(kWudGetStatus)(ctx);
    static const bool on = OpuaHleEnabled("OPUA_HLE_WUD_PUMP");
    if (on && static_cast<int32_t>(ctx->gpr[3]) != static_cast<int32_t>(kWudStateSetup)) {
        OS_HLE_ProcessAlarms(32);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}
REGISTER_NATIVE_WRAPPER_AS(0x802D718C, OpuaWud_GetStatus, "OpuaWud_GetStatus");
