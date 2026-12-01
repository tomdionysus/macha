// SPDX-License-Identifier: GPL-3.0-or-later
// An imported file read as an EPUB, and as the package document Calibre keeps beside a book.
#include "catalogue/epub_metadata.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <span>
#include <string_view>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    const auto read = [&](uint64_t offset, std::span<uint8_t> destination) -> size_t {
        if (offset >= size)
            return 0;
        const auto n = std::min<uint64_t>(destination.size(), size - offset);
        std::memcpy(destination.data(), data + offset, n);
        return static_cast<size_t>(n);
    };
    macha::EpubReadLimits limits;
    limits.max_total_bytes = size_t{4} * 1024 * 1024;
    try {
        (void)macha::read_epub_metadata(size, read, limits);
    } catch (const std::exception&) {
    }
    try {
        (void)macha::read_opf_metadata(std::string_view(reinterpret_cast<const char*>(data), size));
    } catch (const std::exception&) {
    }
    return 0;
}
