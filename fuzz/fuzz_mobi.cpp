// SPDX-License-Identifier: GPL-3.0-or-later
// An imported file read as a MOBI.
#include "catalogue/mobi_metadata.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    const auto read = [&](uint64_t offset, std::span<uint8_t> destination) -> size_t {
        if (offset >= size)
            return 0;
        const auto n = std::min<uint64_t>(destination.size(), size - offset);
        std::memcpy(destination.data(), data + offset, n);
        return static_cast<size_t>(n);
    };
    try {
        (void)macha::read_mobi_metadata(size, read);
    } catch (const std::exception&) {
    }
    return 0;
}
