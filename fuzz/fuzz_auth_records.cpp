// SPDX-License-Identifier: GPL-3.0-or-later
// The session and user records as a peer gossips them and the disk holds them. The first byte picks
// the decoder. Whatever decodes must encode and decode again to the same encoding.
#include "auth/session.hpp"
#include "auth/users.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    if (size == 0)
        return 0;
    const std::span<const uint8_t> bytes(data + 1, size - 1);
    try {
        if (data[0] & 1) {
            const auto encoded = macha::encode_users(macha::decode_users(bytes));
            if (macha::encode_users(macha::decode_users(encoded)) != encoded)
                std::abort();
        } else {
            const auto encoded = macha::encode_sessions(macha::decode_sessions(bytes));
            if (macha::encode_sessions(macha::decode_sessions(encoded)) != encoded)
                std::abort();
        }
    } catch (const std::exception&) {
    }
    return 0;
}
