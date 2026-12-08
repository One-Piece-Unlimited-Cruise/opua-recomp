#pragma once

// OPUA is a single-region (NTSC-U, RIPEAF) build: a guest address is the address in main.dol.
//
//   MKW_GADDR(8018C91C /*mkw:801A9E84*/)       guest function or data address used by HLE code
//   MKW_GADDR_CT(8018C91C /*mkw:801A9E84*/)    same; spelled separately where a constant expression is needed
//
// The /*mkw:...*/ comment records the upstream address tools/rebind-runtime.mjs mapped it from.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace GuestRegion {

struct Facts {
    const char* gameId;
    uint32_t gameCode;
    uint32_t viTvFormat;
    uint32_t mem1ArenaLo;
    // setting.txt defaults for a new NAND
    const char* area;
    const char* model;
    const char* productCode;
    const char* video;
    const char* gameRegion;
};

// OPUA NTSC-U: game code 'RIPE' (title id 00010000-52495045), VI tv format 0 (NTSC), USA setting.txt defaults.
// MEM1 arena lo 0x8045FA80, confirmed in OPUA's OSInit (801837bc): with no BootInfo arena lo and the BI2 debug flag
// below 2 (retail), 8018391c-80183928 compute ALIGN32(0x8045FA68) (_stack_end: __init_registers r1 = bss end
// 0x8044FA68 + 0x10000) and pass it to OSSetArenaLo (80184b94); otherwise __ArenaLo 0x80461A80. The arena hi
// default is 0x81700000 (80183958). The runtime seeds 0x80000030 / 0x8000310C with this value (system_bridge.cpp).
// Source: vault entities/disc-layout (game id, region) and entities/main-dol-layout (DOL, __init_registers).
inline constexpr Facts kFacts = {"RIPEAF", 0x52495045u, 0u, 0x8045FA80u, "USA", "RVL-001(USA)", "LU", "NTSC", "US"};

inline const Facts& CurrentFacts() noexcept { return kFacts; }

} // namespace GuestRegion

#define MKW_GADDR(pal) (0x##pal##u)
#define MKW_GADDR_CT(pal) (0x##pal##u)

// OPUC port markers written by tools/rebind-runtime.mjs.
// OPUC_UNBOUND: an upstream MKWii HLE registration with no OPUC counterpart yet. Compiles to nothing, so the
// translated SDK code at the OPUC address runs instead. The translator's registration regex does not match it.
#ifndef OPUC_UNBOUND
#define OPUC_UNBOUND(...)
#endif
// OPUC_TODO: an upstream MKWii guest address with no OPUC counterpart yet. Many sites are namespace-scope
// constants that are evaluated during static initialization, so the marker cannot be fatal on evaluation. It
// yields a poison guest address 0xF0xxxxxx (low 24 bits of the MKWii address) in an unmapped region: the first
// load/store/call through it faults, and a crash naming 0xF0xxxxxx means "unported MKWii 0x80xxxxxx".
namespace OpucTodo {
[[noreturn]] inline void Fatal(const char* what, uint32_t mkwAddress) noexcept {
    std::fprintf(stderr, "[opuc] FATAL: runtime reached an unported MKWii %s 0x%08X (see projects/opua/rebind_report.md)\n",
                 what, mkwAddress);
    std::fflush(stderr);
    std::abort();
}
inline constexpr uint32_t kPoisonBase = 0xF0000000u;
template <uint32_t Mkw> constexpr uint32_t Address() noexcept { return kPoisonBase | (Mkw & 0x00FFFFFFu); }
inline bool IsPoison(uint32_t address) noexcept { return (address & 0xFF000000u) == kPoisonBase; }
}
#define OPUC_TODO(kind, mkw) OPUC_TODO_##kind(mkw)
#define OPUC_TODO_MKW_GADDR(mkw) (::OpucTodo::Address<0x##mkw##u>())
#define OPUC_TODO_MKW_GADDR_CT(mkw) (::OpucTodo::Address<0x##mkw##u>())

