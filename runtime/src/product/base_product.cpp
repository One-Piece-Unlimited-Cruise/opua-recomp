#include "runtime_product.h"

namespace RuntimeProduct {

const Descriptor& Active() noexcept {
    static constexpr Descriptor descriptor{
        "One Piece: Unlimited Recompilation Adventure",
    };
    return descriptor;
}

} // namespace RuntimeProduct
