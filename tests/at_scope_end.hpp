// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <functional>
#include <utility>

namespace macha::test_support {

// Does `act` when the scope ends, however it ends: a failed REQUIRE included.
struct AtScopeEnd {
    explicit AtScopeEnd(std::function<void()> at_end) : act(std::move(at_end)) {}
    AtScopeEnd(const AtScopeEnd&) = delete;
    AtScopeEnd& operator=(const AtScopeEnd&) = delete;
    ~AtScopeEnd() {
        act();
    }

  private:
    std::function<void()> act;
};

} // namespace macha::test_support
