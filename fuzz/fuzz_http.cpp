// SPDX-License-Identifier: GPL-3.0-or-later
// What a client controls in a request's target and headers: URL decoding of a path or query value,
// and the Range header against a body of a size taken from the input. The ranges served lie inside
// the body, ascending and merged, no more than the cap.
#include "http/http.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <string>
#include <string_view>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    const std::string_view text(reinterpret_cast<const char*>(data), size);
    try {
        (void)macha::http_url_decode(text);
    } catch (const std::exception&) {
    }

    if (size < sizeof(uint64_t))
        return 0;
    uint64_t body_size{};
    std::memcpy(&body_size, data, sizeof body_size);
    macha::HttpRequest request;
    request.method = "GET";
    request.headers["range"] = std::string(text.substr(sizeof body_size));
    try {
        const auto range = macha::parse_range(request, body_size);
        if ((range.unsatisfiable && !range.ranges.empty()) ||
            range.ranges.size() > macha::kMaxRangeSpecs)
            std::abort();
        // Each part is inside the body and non-empty; parts ascend with a gap
        // between them, since overlapping and adjacent ones are merged.
        uint64_t floor = 0;
        bool first = true;
        for (const auto& part : range.ranges) {
            if (!part.length || part.offset > body_size || part.length > body_size - part.offset ||
                (!first && part.offset <= floor))
                std::abort();
            floor = part.offset + part.length;
            first = false;
        }
    } catch (const std::exception&) {
    }
    return 0;
}
