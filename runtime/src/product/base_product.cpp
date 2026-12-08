#include "runtime_product.h"

namespace RuntimeProduct {

const Descriptor& Active() noexcept {
    static constexpr Descriptor descriptor{
        "One Piece: Recompiled Adventure",
    };
    return descriptor;
}

} // namespace RuntimeProduct
