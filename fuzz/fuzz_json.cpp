// SPDX-License-Identifier: GPL-3.0-or-later
// Json::parse over any bytes: a request body, a peer's answer, a metadata provider's reply. A
// document that parses must dump to text that parses again to the same dump.
#include "json.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <string>
#include <string_view>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    const std::string_view text(reinterpret_cast<const char*>(data), size);
    std::string first;
    try {
        first = macha::Json::parse(text).dump();
    } catch (const std::exception&) {
        return 0;
    }
    if (macha::Json::parse(first).dump() != first)
        std::abort();
    return 0;
}
