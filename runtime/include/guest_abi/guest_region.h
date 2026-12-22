#pragma once

// OPUA supports several releases of the game (one projects/<id>/recomp.yml each). The runtime sources name every
// guest address by its address in the CANONICAL release, NTSC-U RIPEAF (projects/opua). A build for another release
// translates that release's main.dol and maps each canonical address to the release's own address through the
// release's address map (projects/<id>/address_map.tsv, emitted by the translator into generated/RuntimeConfig.h and
// published by runtime/game/runtime_config_values.cpp). The NTSC-U build has no map: every address is itself.
//
//   MKW_GADDR(8018C91C /*mkw:801A9E84*/)       guest function or data address used by HLE code (canonical NTSC-U)
//   MKW_GADDR_CT(8018C91C /*mkw:801A9E84*/)    the canonical NTSC-U address as a constant expression. Only for tables
//                                              that are mapped later with GuestRegion::Map; never dereference it.
//
// Registrations (PPC_NATIVE_OVERRIDE, REGISTER_NATIVE_*) take canonical addresses too; AbiTrampoline maps them, and a
// native whose function has no counterpart in the running release is not registered (the translated code runs).
// The /*mkw:...*/ comment records the upstream address tools/rebind-runtime.mjs mapped it from.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// Per installation (runtime/game/runtime_config_values.cpp, from generated/RuntimeConfig.h). Constant-initialized,
// so they are valid while static registrations run.
namespace GuestRelease {
extern const char* const kGameId;                 // boot.bin game id of the translated release, e.g. "RIPEAF"
extern const uint32_t kDiscRevision;              // disc header revision byte (recomp.yml project.disc_revision)
extern const uint32_t kAddressCount;              // rows of the canonical -> release map (0 for the canonical release)
extern const uint32_t* const kCanonicalAddresses; // ascending canonical (NTSC-U) addresses
extern const uint32_t* const kReleaseAddresses;   // the release address of each row
// recomp.yml runtime.disabled_features: runtime features this release does not have (OPUA_RELEASE_FEATURE). The
// translator drops the registrations of a file gated on one of them, so both sides agree on every native.
extern const uint32_t kDisabledFeatureCount;
extern const char* const* const kDisabledFeatures;
} // namespace GuestRelease

namespace GuestRegion {

struct Facts {
    const char* gameId;
    uint32_t discRevision;  // disc header byte 7 (the disc revision); releases sharing a game id differ by it
    uint32_t gameCode;
    uint32_t viTvFormat;
    uint32_t mem1ArenaLo;
    // setting.txt defaults for a new NAND
    const char* area;
    const char* model;
    const char* productCode;
    const char* video;
    const char* gameRegion;
    // DOL layout the runtime needs besides mapped addresses
    uint32_t ctorsStart;   // .ctors section (__init_cpp walks it; the runtime must not construct the DOL's statics again)
    uint32_t bssEnd;       // end of main.dol's bss (DOL header 0xD8 + 0xDC)
    uint32_t discMakerId;  // low-memory 0x80000004: boot.bin bytes 4..7 as the apploader leaves them (maker "AF", disc 1)
    // SDK and game differences the HLE follows
    uint32_t kpadStatusSize;  // sizeof(KPADStatus) of the linked KPAD: KPADRead fills `length` records of this size
    bool utf16Text;           // the game keeps its text as UTF-16 (the Unlimited Cruise PAL discs do); both OPUA releases keep 8-bit text
    uint32_t titleIosVersion; // low memory 0x80003140 / 0x80003188: the IOS the disc TMD names (major << 16 | revision)
};

// OPUA NTSC-U: game code 'RIPE' (title id 00010000-52495045), VI tv format 0 (NTSC), USA setting.txt defaults.
// MEM1 arena lo 0x8045FA80, confirmed in OPUA's OSInit (801837bc): with no BootInfo arena lo and the BI2 debug flag
// below 2 (retail), 8018391c-80183928 compute ALIGN32(0x8045FA68) (_stack_end: __init_registers r1 = bss end
// 0x8044FA68 + 0x10000) and pass it to OSSetArenaLo (80184b94); otherwise __ArenaLo 0x80461A80. The arena hi
// default is 0x81700000 (80183958). The runtime seeds 0x80000030 / 0x8000310C with this value (system_bridge.cpp).
// Source: vault entities/disc-layout (game id, region) and entities/main-dol-layout (DOL, __init_registers).
// Title IOS21 (disc TMD system version 0x0000000100000015), .ctors 0x8034A120 (DOL data section 2), KPADStatus 0x84.
inline constexpr Facts kUsa = {"RIPEAF", 0u, 0x52495045u, 0u, 0x8045FA80u, "USA", "RVL-001(USA)", "LU", "NTSC", "US",
                               0x8034A120u, 0x8044FA68u, 0x41460100u, 0x84u, false, 0x0015040Fu};

// OPUA NTSC-J (projects/opua-jp): game code 'RIPJ' (title id 00010000-5249504a), JPN setting.txt defaults. Arena lo:
// JP OSInit 8017ba40-8017ba4c is the same code as NTSC-U 8018391c with _stack_end 0x80452508 (bss end 0x80442508 +
// 0x10000), so ALIGN32 gives 0x80452520. Title IOS17 (disc TMD system version 0x0000000100000011); 0x00110408 is
// Dolphin's IOS17 row (VersionInfo.cpp). KPADStatus 0x84 (mulli 0x84 at 801c4a00 / 801c4d8c in KPAD, as NTSC-U
// 801c9f9c / 801ca324).
inline constexpr Facts kJp = {"RIPJAF", 0u, 0x5249504Au, 0u, 0x80452520u, "JPN", "RVL-001(JPN)", "LJH", "NTSC", "JP",
                              0x803418C0u, 0x80442508u, 0x41460100u, 0x84u, false, 0x00110408u};
inline constexpr const Facts* kReleases[] = {&kUsa, &kJp};

// The canonical layout: the range of main.dol (code, data, bss) whose addresses differ between releases. Low memory
// (0x80000000-0x80003FFF), the arenas, MEM2 and hardware registers are the same in every release.
inline constexpr uint32_t kCanonicalDolStart = 0x80004000u;
inline constexpr uint32_t kCanonicalDolEnd = kUsa.bssEnd;

[[noreturn]] inline void FatalUnknownRelease() noexcept {
    std::fprintf(stderr, "[opua] FATAL: this build was translated for release '%s' revision %u, which the runtime does not know\n",
                 GuestRelease::kGameId ? GuestRelease::kGameId : "(null)", static_cast<unsigned>(GuestRelease::kDiscRevision));
    std::fflush(stderr);
    std::abort();
}

inline const Facts& CurrentFacts() noexcept {
    static const Facts* const facts = [] {
        for (const Facts* candidate : kReleases) {
            if (GuestRelease::kGameId && std::strcmp(candidate->gameId, GuestRelease::kGameId) == 0 &&
                candidate->discRevision == GuestRelease::kDiscRevision) {
                return candidate;
            }
        }
        FatalUnknownRelease();
    }();
    return *facts;
}

inline bool IsCanonicalRelease() noexcept { return GuestRelease::kAddressCount == 0; }

// The poison returned for a canonical address with no counterpart in this release: 0xF1xxxxxx (low 24 bits of the
// canonical address) in an unmapped region, so the first access through it faults and names the address.
inline constexpr uint32_t kUnmappedPoisonBase = 0xF1000000u;
inline bool IsUnmappedPoison(uint32_t address) noexcept { return (address & 0xFF000000u) == kUnmappedPoisonBase; }

// The release's address for canonical address `pal`, or 0 when the release has no counterpart.
inline uint32_t TryMap(uint32_t pal) noexcept {
    if (IsCanonicalRelease() || pal < kCanonicalDolStart || pal >= kCanonicalDolEnd) return pal;
    const uint32_t* first = GuestRelease::kCanonicalAddresses;
    size_t count = GuestRelease::kAddressCount;
    while (count > 0) {  // lower_bound
        const size_t half = count / 2;
        if (first[half] < pal) {
            first += half + 1;
            count -= half + 1;
        } else {
            count = half;
        }
    }
    const size_t index = static_cast<size_t>(first - GuestRelease::kCanonicalAddresses);
    if (index < GuestRelease::kAddressCount && *first == pal) return GuestRelease::kReleaseAddresses[index];
    return 0;
}

// The release's address for canonical address `pal`; the poison 0xF1xxxxxx (reported once) when there is none.
inline uint32_t Map(uint32_t pal) noexcept {
    if (const uint32_t mapped = TryMap(pal)) return mapped;
    std::fprintf(stderr, "[opua] release %s has no counterpart of canonical (NTSC-U) address 0x%08X; see address_map.tsv\n",
                 CurrentFacts().gameId, pal);
    return kUnmappedPoisonBase | (pal & 0x00FFFFFFu);
}

// The canonical (NTSC-U) address of release address `address`, or 0. For diagnostics and tables keyed by canonical address.
inline uint32_t TryUnmap(uint32_t address) noexcept {
    if (IsCanonicalRelease()) return address;
    for (uint32_t i = 0; i < GuestRelease::kAddressCount; ++i) {
        if (GuestRelease::kReleaseAddresses[i] == address) return GuestRelease::kCanonicalAddresses[i];
    }
    return 0;
}

// The release address to register a native at, given its canonical address: 0 (do not register; the release's
// translated code runs) when the release has no counterpart or `enabled` (the registering file's OPUA_NATIVE_GATE) is
// false. Only wrappers and _AS registrations may be gated: a PPC_NATIVE_OVERRIDE excludes the base translation in
// the translator, so gating one off would leave its address without code.
inline uint32_t NativeAddress(uint32_t pal, bool enabled) noexcept { return enabled ? TryMap(pal) : 0u; }

// Releases whose game text is UTF-16 (the runtime's own in-game texts and the PC key rewording write UTF-16).
inline bool ReleaseHasUtf16Text() noexcept { return CurrentFacts().utf16Text; }

// Whether the running release has the runtime feature `name` (not listed in recomp.yml runtime.disabled_features).
// Features:
//   pc_game_features  the PC additions that patch the game's own menus, texts and fishing (pause Cheats / Debug pages,
//                     AI view, PC key art in tutorials, PC fishing). Written against NTSC-U RIPEAF; NTSC-J RIPJAF has them
//                     too (Shift-JIS texts through hle/opua/game_text.h, its menu functions through address_overrides).
//                     A release that lists it in disabled_features keeps input, camera, sound and the F10 bar.
inline bool ReleaseHasFeature(const char* name) noexcept {
    for (uint32_t i = 0; i < GuestRelease::kDisabledFeatureCount; ++i) {
        if (std::strcmp(GuestRelease::kDisabledFeatures[i], name) == 0) return false;
    }
    return true;
}

// Mapped once per address and process.
template <uint32_t Pal>
inline uint32_t MappedAddress() noexcept {
    static const uint32_t mapped = Map(Pal);
    return mapped;
}

} // namespace GuestRegion

#define MKW_GADDR(pal) (::GuestRegion::MappedAddress<0x##pal##u>())

// A runtime feature of the release (GuestRegion::ReleaseHasFeature). A file gated on one writes
//   #define OPUA_NATIVE_GATE OPUA_RELEASE_FEATURE(name)
// in exactly this spelling: the translator reads it to drop the file's registrations for a release without `name`.
#define OPUA_RELEASE_FEATURE(name) (::GuestRegion::ReleaseHasFeature(#name))
#define MKW_GADDR_CT(pal) (0x##pal##u)

// OPUA port markers written by tools/rebind-runtime.mjs.
// OPUA_UNBOUND: an upstream MKWii HLE registration with no OPUA counterpart yet. Compiles to nothing, so the
// translated SDK code at the OPUA address runs instead. The translator's registration regex does not match it.
#ifndef OPUA_UNBOUND
#define OPUA_UNBOUND(...)
#endif
// OPUA_TODO: an upstream MKWii guest address with no OPUA counterpart yet. Many sites are namespace-scope
// constants that are evaluated during static initialization, so the marker cannot be fatal on evaluation. It
// yields a poison guest address 0xF0xxxxxx (low 24 bits of the MKWii address) in an unmapped region: the first
// load/store/call through it faults, and a crash naming 0xF0xxxxxx means "unported MKWii 0x80xxxxxx".
namespace OpuaTodo {
[[noreturn]] inline void Fatal(const char* what, uint32_t mkwAddress) noexcept {
    std::fprintf(stderr, "[opua] FATAL: runtime reached an unported MKWii %s 0x%08X (see projects/opua/rebind_report.md)\n",
                 what, mkwAddress);
    std::fflush(stderr);
    std::abort();
}
inline constexpr uint32_t kPoisonBase = 0xF0000000u;
template <uint32_t Mkw> constexpr uint32_t Address() noexcept { return kPoisonBase | (Mkw & 0x00FFFFFFu); }
inline bool IsPoison(uint32_t address) noexcept { return (address & 0xFF000000u) == kPoisonBase; }
}
#define OPUA_TODO(kind, mkw) OPUA_TODO_##kind(mkw)
#define OPUA_TODO_MKW_GADDR(mkw) (::OpuaTodo::Address<0x##mkw##u>())
#define OPUA_TODO_MKW_GADDR_CT(mkw) (::OpuaTodo::Address<0x##mkw##u>())

