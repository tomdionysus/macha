// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/xmltv_guide.hpp"
#include "test_framework.hpp"

#include <algorithm>
#include <string>

using namespace macha;

namespace {

constexpr int64_t hour = 3'600'000;
constexpr int64_t noon = 1'798'113'600'000; // 2026-12-24 12:00 UTC

// Read `piece` bytes at a time, for tide.quay from noon to six.
XmltvReader::Guide read(std::string_view text, size_t piece = 4096) {
    XmltvReader reader({"tide.quay"}, noon, noon + 6 * hour);
    for (size_t at = 0; at < text.size(); at += piece)
        reader.feed(text.substr(at, piece));
    return reader.finish();
}

std::string programme(std::string_view start, std::string_view stop, std::string_view inside,
                      std::string_view channel = "tide.quay") {
    return "<programme start=\"" + std::string(start) + "\" stop=\"" + std::string(stop) +
           "\" channel=\"" + std::string(channel) + "\">" + std::string(inside) + "</programme>\n";
}

bool refused(std::string_view text) {
    try {
        (void)read(text);
    } catch (const XmltvError&) {
        return true;
    }
    return false;
}

} // namespace

MACHA_FAST_TEST("live_xmltv", test_times_are_read_with_their_zone) {
    CHECK(xmltv_time_unix_ms("20261224120000 +0000") == noon);
    CHECK(xmltv_time_unix_ms("20261224120000") == noon);
    CHECK(xmltv_time_unix_ms("202612241200 Z") == noon);
    CHECK(xmltv_time_unix_ms("20261224133000 +0130") == noon);
    CHECK(xmltv_time_unix_ms("20261224070000 -0500") == noon);
    CHECK(xmltv_time_unix_ms("20261224") == noon - 12 * hour);
    for (const auto* bad :
         {"", "2026", "20261324120000", "20260230120000", "20261224250000", "20261224120000 +01",
          "20261224120000 CET", "202612241", "tomorrow", "19690101000000"})
        CHECK(!xmltv_time_unix_ms(bad));
}

MACHA_FAST_TEST("live_xmltv", test_a_guide_is_read_whatever_its_pieces) {
    const auto text =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE tv SYSTEM \"xmltv.dtd\">\n<tv>\n"
        "<channel id=\"tide.quay\"><display-name>Tide</display-name></channel>\n" +
        programme("20261224140000 +0000", "20261224150000 +0000", "<title>Later</title>") +
        programme("20261224130000 +0100", "20261224130000 +0000",
                  "<title lang=\"en\">\n Nets &amp; Lines </title><title lang=\"fr\">Filets</title>"
                  "<desc><![CDATA[Mending <them>.]]></desc><category>Craft</category>"
                  "<icon src=\"file:///a.png\"/><icon src=\"https://quay.example/n.png\"/>"
                  "<credits><director>Someone</director></credits>") +
        "</tv>\n";
    for (const size_t piece : {size_t{1}, size_t{7}, text.size()}) {
        const auto guide = read(text, piece);
        REQUIRE(guide.size() == 1);
        const auto& programmes = guide.at("tide.quay");
        REQUIRE(programmes.size() == 2);
        const LiveProgramme nets{noon,           noon + hour,
                                 "Nets & Lines", "Mending <them>.",
                                 "Craft",        "https://quay.example/n.png"};
        CHECK(programmes[0] == nets);
        CHECK(programmes[1].title == "Later");
    }
}

MACHA_FAST_TEST("live_xmltv", test_what_a_guide_says_of_an_episode_is_read) {
    const auto one = [](std::string_view inside) {
        return read("<tv>" +
                    programme("20261224120000", "20261224130000",
                              "<title>T</title>" + std::string(inside)) +
                    "</tv>")
            .at("tide.quay")
            .at(0);
    };
    const auto full = one("<sub-title> Low Water </sub-title>"
                          "<episode-num system=\"xmltv_ns\">1.4.</episode-num>"
                          "<episode-num system=\"onscreen\">S2 E5</episode-num>"
                          "<episode-num>6</episode-num><live/>");
    CHECK(!full.subtitle.empty());
    CHECK(full.subtitle == "Low Water");
    CHECK(full.episode == "S2 E5");
    CHECK(full.live == true);
    CHECK(!full.repeat.has_value());
    CHECK(one("<episode-num system=\"xmltv_ns\">1.4.</episode-num>").episode.empty());
    CHECK(one("<episode-num>6</episode-num>").episode == "6");
    CHECK(one("<previously-shown start=\"20250101\"/>").repeat == true);
    CHECK(one("<new/>").repeat == false);
    CHECK(one("<premiere>First</premiere>").repeat == false);
    CHECK(!one("").live.has_value());
}

MACHA_FAST_TEST("live_xmltv", test_only_wanted_programmes_are_kept) {
    const auto title = "<title>T</title>";
    const auto guide =
        read("<tv>" + programme("20261224110000", "20261224120000", title) +
             programme("20261224113000", "20261224120001", title) +
             programme("20261224175959", "20261224190000", title) +
             programme("20261224180000", "20261224190000", title) +
             programme("20261224130000", "20261224130000", title) +
             programme("20261224130000", "20261224140000", "<desc>No title</desc>") +
             programme("20261224130000", "20261224140000", title, "other") + "</tv>");
    REQUIRE(guide.size() == 1);
    const auto& programmes = guide.at("tide.quay");
    REQUIRE(programmes.size() == 2);
    CHECK(programmes[0].start_unix_ms == noon - hour / 2);
    CHECK(programmes[1].start_unix_ms == noon + 6 * hour - 1000);
}

MACHA_FAST_TEST("live_xmltv", test_what_it_keeps_fits_the_protocol) {
    std::string text = "<tv>";
    for (size_t i = 0; i <= live_programmes_max; ++i)
        text += programme("20261224130000", "20261224140000",
                          "<title>" + std::string(i == 0 ? 5000 : 1, 'n') + "</title>");
    const auto guide = read(text + "</tv>");
    const auto& programmes = guide.at("tide.quay");
    CHECK(programmes.size() == live_programmes_max);
    CHECK(programmes[0].title.size() == live_name_max_bytes);
}

MACHA_FAST_TEST("live_xmltv", test_what_is_no_whole_guide_is_refused) {
    CHECK(refused(""));
    CHECK(refused("not found"));
    CHECK(refused("<html><body/></html>"));
    CHECK(refused("<tv>" + programme("20261224130000", "20261224140000", "<title>T</title>")));
    CHECK(!refused("<tv></tv>"));
    // An outside entity is never read into the text.
    const auto tricked = [] {
        try {
            const auto guide = read(
                "<!DOCTYPE tv [<!ENTITY f SYSTEM \"file:///etc/passwd\">]><tv>" +
                programme("20261224130000", "20261224140000", "<title>T&f;</title>") + "</tv>");
            return std::ranges::any_of(guide, [](const auto& entry) {
                return std::ranges::any_of(entry.second,
                                           [](const auto& p) { return p.title != "T"; });
            });
        } catch (const XmltvError&) {
            return false;
        }
    }();
    CHECK(!tricked);
}
