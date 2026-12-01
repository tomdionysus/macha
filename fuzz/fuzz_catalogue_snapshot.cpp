// SPDX-License-Identifier: GPL-3.0-or-later
// A catalogue snapshot as a peer sends it and the store keeps it. Whatever decodes must encode and
// decode again to the same encoding.
#include "catalogue/catalogue.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    try {
        const auto encoded = macha::encode_catalogue(macha::decode_catalogue({data, size}));
        if (macha::encode_catalogue(macha::decode_catalogue(encoded)) != encoded)
            std::abort();
    } catch (const std::exception&) {
    }
    return 0;
}
