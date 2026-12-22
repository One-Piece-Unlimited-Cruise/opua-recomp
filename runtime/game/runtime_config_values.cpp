#include "guest_small_data.h"
#include "guest_abi/guest_region.h"

#include "generated/RuntimeConfig.h"

namespace GuestSmallData {
extern const uint32_t kSda1Base = RuntimeConfig::SDA1_BASE;
extern const uint32_t kSda2Base = RuntimeConfig::SDA2_BASE;
} // namespace GuestSmallData

// The translated release and its canonical (NTSC-U) -> release address map (guest_abi/guest_region.h). Constant
// initialization: the runtime's static native registrations read these before main.
namespace GuestRelease {
extern const char* const kGameId = RuntimeConfig::GAME_ID;
extern const uint32_t kDiscRevision = RuntimeConfig::DISC_REVISION;
extern const uint32_t kAddressCount = RuntimeConfig::ADDRESS_MAP_COUNT;
extern const uint32_t* const kCanonicalAddresses = RuntimeConfig::ADDRESS_MAP_COUNT ? RuntimeConfig::ADDRESS_MAP_CANONICAL : nullptr;
extern const uint32_t* const kReleaseAddresses = RuntimeConfig::ADDRESS_MAP_COUNT ? RuntimeConfig::ADDRESS_MAP_RELEASE : nullptr;
} // namespace GuestRelease

namespace GuestRelease {
extern const uint32_t kDisabledFeatureCount = RuntimeConfig::DISABLED_FEATURE_COUNT;
extern const char* const* const kDisabledFeatures = RuntimeConfig::DISABLED_FEATURES;
} // namespace GuestRelease
