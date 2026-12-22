// Test executables link runtime sources without the per-installation glue (runtime/game/runtime_config_values.cpp,
// which needs generated/RuntimeConfig.h). They run as the canonical release, NTSC-U RIPEAF: no address map, so every
// guest address is itself (guest_abi/guest_region.h).
#include "guest_abi/guest_region.h"

namespace GuestRelease {
extern const char* const kGameId = "RIPEAF";
extern const uint32_t kDiscRevision = 0;
extern const uint32_t kAddressCount = 0;
extern const uint32_t* const kCanonicalAddresses = nullptr;
extern const uint32_t* const kReleaseAddresses = nullptr;
} // namespace GuestRelease
namespace GuestRelease {
extern const uint32_t kDisabledFeatureCount = 0;
extern const char* const* const kDisabledFeatures = nullptr;
} // namespace GuestRelease
