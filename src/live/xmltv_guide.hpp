// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "live/live_protocol.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace macha {

class XmltvError : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

// "20261224183000 +0100", its zone UTC when it names none and its smaller parts
// zero when it leaves them out; nothing for a time that does not exist.
std::optional<int64_t> xmltv_time_unix_ms(std::string_view text);

// Reads an XMLTV guide piece by piece, so its size costs no memory: only the
// programmes of the wanted channels inside the window are kept.
class XmltvReader {
  public:
    using Guide = std::map<std::string, std::vector<LiveProgramme>, std::less<>>;

    // Keeps what ends after `from_unix_ms` and starts before `until_unix_ms`.
    XmltvReader(std::set<std::string, std::less<>> channels, int64_t from_unix_ms,
                int64_t until_unix_ms);
    ~XmltvReader();
    XmltvReader(const XmltvReader&) = delete;
    XmltvReader& operator=(const XmltvReader&) = delete;

    void feed(std::string_view bytes); // throws XmltvError
    // The guide by the list's channel ids, each by start and fitting the live
    // protocol. Throws XmltvError for a document that is not whole.
    Guide finish();

  private:
    struct Parse;
    std::unique_ptr<Parse> parse_;
};

} // namespace macha
