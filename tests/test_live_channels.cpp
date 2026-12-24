// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/live_channels.hpp"
#include "test_framework.hpp"

#include <stdexcept>
#include <string>
#include <vector>

using namespace macha;

namespace {

constexpr size_t plenty = size_t{1} << 20;

LiveChannel channel(const std::string& id) {
    return {id, "Channel " + id, "", "", ""};
}

LiveGuideUpdate guide_of(const std::string& id, const std::string& title) {
    return {id, {{1000, 2000, title, "", "", ""}}};
}

LiveGraphicsUpdate graphics_of(const std::string& id, const std::string& text) {
    return {id, {{"g", "score", text, "", {}, {}}}};
}

std::vector<std::string> ids(const LiveChannels& channels) {
    std::vector<std::string> out;
    for (const auto& entry : channels.list())
        out.push_back(entry.id);
    return out;
}

using Ids = std::vector<std::string>;

bool refused(const std::vector<std::string>& sources) {
    try {
        const LiveChannels channels(sources, plenty);
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

} // namespace

MACHA_FAST_TEST("live_channels", test_channels_are_listed_by_source_in_the_order_given) {
    LiveChannels channels({"quay", "harbour-2"}, plenty);
    CHECK(channels.list().empty());
    channels.set_channels("harbour-2", {channel("a")});
    channels.set_channels("quay", {channel("b"), channel("a")});
    CHECK(ids(channels) == (Ids{"quay:b", "quay:a", "harbour-2:a"}));
    // A list replaces the one before it.
    channels.set_channels("quay", {channel("c")});
    CHECK(ids(channels) == (Ids{"quay:c", "harbour-2:a"}));
}

MACHA_FAST_TEST("live_channels", test_a_source_that_goes_down_keeps_its_channels) {
    LiveChannels channels({"quay", "harbour"}, plenty);
    channels.set_available("quay", true);
    channels.set_available("harbour", true);
    channels.set_channels("quay", {channel("a")});
    channels.set_channels("harbour", {channel("a")});
    CHECK(channels.set_guide("quay", guide_of("a", "Tide")));
    REQUIRE(channels.find("quay:a").has_value());
    CHECK(channels.find("quay:a")->available);

    channels.set_available("quay", false);
    CHECK(ids(channels) == (Ids{"quay:a", "harbour:a"}));
    CHECK(!channels.find("quay:a")->available);
    CHECK(channels.find("harbour:a")->available);
    CHECK(channels.guide("quay:a")->size() == 1);
}

MACHA_FAST_TEST("live_channels", test_a_channel_is_found_by_its_global_id) {
    LiveChannels channels({"quay"}, plenty);
    channels.set_channels("quay", {channel("a:b")});
    const auto entry = channels.find("quay:a:b");
    REQUIRE(entry.has_value());
    CHECK(entry->source == "quay");
    CHECK(entry->channel == channel("a:b"));
    for (const auto* id : {"quay:a", "quay", "quay:", "harbour:a:b", ""}) {
        CHECK(!channels.find(id));
        CHECK(!channels.guide(id));
        CHECK(!channels.graphics(id));
    }
    // There, with nothing said of it yet.
    REQUIRE(channels.guide("quay:a:b") != nullptr);
    CHECK(channels.guide("quay:a:b")->empty());
    REQUIRE(channels.graphics("quay:a:b") != nullptr);
    CHECK(channels.graphics("quay:a:b")->empty());
}

MACHA_FAST_TEST("live_channels", test_guides_and_graphics_go_with_their_channel) {
    LiveChannels channels({"quay"}, plenty);
    CHECK(!channels.set_guide("quay", guide_of("a", "Tide")));
    CHECK(!channels.set_graphics("quay", graphics_of("a", "2 - 1")));

    channels.set_channels("quay", {channel("a"), channel("b")});
    CHECK(channels.set_guide("quay", guide_of("a", "Tide")));
    CHECK(channels.set_graphics("quay", graphics_of("a", "2 - 1")));
    // Neither replaces the other, and a new channel list keeps both.
    channels.set_channels("quay", {channel("b"), channel("a")});
    CHECK(channels.guide("quay:a")->at(0).title == "Tide");
    CHECK(channels.graphics("quay:a")->at(0).text == "2 - 1");
    CHECK(channels.guide("quay:b")->empty());

    channels.set_channels("quay", {channel("b")});
    channels.set_channels("quay", {channel("a")});
    CHECK(channels.guide("quay:a")->empty());
    CHECK(channels.graphics("quay:a")->empty());
}

MACHA_FAST_TEST("live_channels", test_a_reader_keeps_the_guide_it_was_given) {
    LiveChannels channels({"quay"}, plenty);
    channels.set_channels("quay", {channel("a")});
    CHECK(channels.set_guide("quay", guide_of("a", "Tide")));
    const auto before = channels.guide("quay:a");
    CHECK(channels.set_guide("quay", guide_of("a", "Ebb")));
    CHECK(before->at(0).title == "Tide");
    CHECK(channels.guide("quay:a")->at(0).title == "Ebb");
}

MACHA_FAST_TEST("live_channels", test_what_a_source_may_keep_is_bounded) {
    // Room for one guide and one graphic, each with a text of 100 bytes.
    const std::string text(100, 't');
    const size_t room = sizeof(LiveProgramme) + 100 + sizeof(LiveGraphic) + 1 + 5 + 100;
    LiveChannels channels({"quay", "harbour"}, room);
    channels.set_channels("quay", {channel("a"), channel("b")});
    channels.set_channels("harbour", {channel("a")});
    CHECK(channels.set_guide("quay", guide_of("a", text)));
    CHECK(channels.set_graphics("quay", graphics_of("a", text)));
    // Full: a second channel's is not kept, nor a larger one in a kept one's place.
    CHECK(!channels.set_guide("quay", guide_of("b", "")));
    CHECK(!channels.set_guide("quay", guide_of("a", text + "t")));
    CHECK(!channels.set_graphics("quay", graphics_of("a", text + "t")));
    CHECK(channels.guide("quay:a")->at(0).title == text);
    CHECK(channels.graphics("quay:a")->at(0).text == text);
    // One of the same size takes its place, and another source has its own room.
    CHECK(channels.set_guide("quay", guide_of("a", std::string(100, 'u'))));
    CHECK(channels.set_guide("harbour", guide_of("a", text)));
    // A channel that goes gives its room back.
    channels.set_channels("quay", {channel("b")});
    CHECK(channels.set_guide("quay", guide_of("b", text)));
    CHECK(channels.set_graphics("quay", graphics_of("b", text)));
}

MACHA_FAST_TEST("live_channels", test_a_source_has_a_plain_name_of_its_own) {
    CHECK(!refused({}));
    CHECK(!refused({"quay-1", "2"}));
    CHECK(refused({""}));
    CHECK(refused({"Quay"}));
    CHECK(refused({"quay:1"}));
    CHECK(refused({"quay", "harbour", "quay"}));

    LiveChannels channels({"quay"}, plenty);
    bool unknown = false;
    try {
        channels.set_available("harbour", true);
    } catch (const std::out_of_range&) {
        unknown = true;
    }
    CHECK(unknown);
}
