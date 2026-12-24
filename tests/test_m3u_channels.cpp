// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/m3u_channels.hpp"
#include "test_framework.hpp"

#include <string>

using namespace macha;

namespace {

bool refused(std::string_view text) {
    try {
        (void)parse_m3u_channels(text);
    } catch (const M3uError&) {
        return true;
    }
    return false;
}

} // namespace

MACHA_FAST_TEST("live_m3u", test_a_list_gives_its_channels_and_its_guide) {
    const auto list = parse_m3u_channels(
        "\xEF\xBB\xBF#EXTM3U "
        "x-tvg-url=\"https://quay.example/guide.xml.gz,https://b.example/g\"\r\n"
        "#EXTINF:-1 tvg-id=\"tide.quay\" tvg-chno=\"5.1\" tvg-logo=\"https://quay.example/t.png\" "
        "group-title=\"Sea, sand\",Tide Table, Live\r\n"
        "#EXTVLCOPT:http-user-agent=Quay Player/1\r\n"
        "#EXTVLCOPT:http-referrer=https://quay.example/\r\n"
        "https://quay.example/tide.m3u8?key=1\r\n"
        "\r\n"
        "#EXTINF:-1,Harbour Radio\n"
        "#EXTGRP:Radio\n"
        "# a comment\n"
        "http://quay.example/radio");
    CHECK(list.guide_url == "https://quay.example/guide.xml.gz");
    CHECK(list.passed_over == 0);
    REQUIRE(list.channels.size() == 2);
    const auto& tide = list.channels[0];
    CHECK((tide.channel == LiveChannel{"tide.quay", "Tide Table, Live", "5.1", "Sea, sand",
                                       "https://quay.example/t.png"}));
    CHECK(tide.guide_id == "tide.quay");
    CHECK(tide.url == "https://quay.example/tide.m3u8?key=1");
    CHECK(
        (tide.headers == std::map<std::string, std::string>{{"User-Agent", "Quay Player/1"},
                                                            {"Referer", "https://quay.example/"}}));
    // Nothing of the first is left on the second.
    const auto& radio = list.channels[1];
    CHECK((radio.channel == LiveChannel{"Harbour Radio", "Harbour Radio", "", "Radio", ""}));
    CHECK(radio.guide_id.empty());
    CHECK(radio.headers.empty());
}

MACHA_FAST_TEST("live_m3u", test_every_channel_has_an_id_of_its_own) {
    const auto list = parse_m3u_channels("#EXTM3U\n"
                                         "#EXTINF:-1 tvg-id=\"a\",One\nhttp://quay.example/1\n"
                                         "#EXTINF:-1 tvg-id=\"a#2\",Two\nhttp://quay.example/2\n"
                                         "#EXTINF:-1 tvg-id=\"a\",Three\nhttp://quay.example/3\n"
                                         "#EXTINF:-1 tvg-id=\"\",a\nhttp://quay.example/4\n");
    REQUIRE(list.channels.size() == 4);
    CHECK(list.channels[0].channel.id == "a");
    CHECK(list.channels[1].channel.id == "a#2");
    CHECK(list.channels[2].channel.id == "a#3");
    CHECK(list.channels[2].guide_id == "a");
    CHECK(list.channels[3].channel.id == "a#4");
}

MACHA_FAST_TEST("live_m3u", test_what_macha_may_not_open_is_passed_over) {
    const auto list = parse_m3u_channels(
        "#EXTM3U\n"
        "#EXTINF:-1,A file\nfile:///etc/passwd\n"
        "#EXTINF:-1,A path\nvideo.ts\n"
        "http://quay.example/nameless\n"
        "#EXTINF:-1 tvg-logo=\"file:///a.png\" tvg-name=\"Named\"\nsrt://quay.example:9000\n");
    CHECK(list.passed_over == 3);
    REQUIRE(list.channels.size() == 1);
    CHECK(list.channels[0].channel.name == "Named");
    CHECK(list.channels[0].channel.logo_url.empty());
}

MACHA_FAST_TEST("live_m3u", test_what_it_gives_fits_the_protocol) {
    const auto list =
        parse_m3u_channels("#EXTM3U\n#EXTINF:-1 tvg-id=\"" + std::string(1000, 'i') +
                           "\",caf\xE9 " + std::string(1000, 'n') + "\nhttp://quay.example/1\n");
    REQUIRE(list.channels.size() == 1);
    CHECK(list.channels[0].channel.id.size() <= live_id_max_bytes);
    CHECK(list.channels[0].channel.name.size() == live_name_max_bytes);
    CHECK(list.channels[0].channel.name.starts_with("caf\xEF\xBF\xBD n"));
}

MACHA_FAST_TEST("live_m3u", test_what_is_no_channel_list_is_refused) {
    CHECK(refused(""));
    CHECK(refused("<html>\n<body>Gone</body>"));
    CHECK(refused("#EXTM3U\n#EXT-X-TARGETDURATION:6\n#EXTINF:6,\nhttp://quay.example/1.ts\n"));
    std::string many = "#EXTM3U\n";
    for (size_t i = 0; i < live_channels_max; ++i)
        many += "#EXTINF:-1,c\nhttp://quay.example/\n";
    CHECK(!refused(many));
    CHECK(refused(many + "#EXTINF:-1,c\nhttp://quay.example/\n"));
    // An unfinished quote is read to the line's end.
    CHECK(parse_m3u_channels("#EXTM3U\n#EXTINF:-1 tvg-name=\"Open\nhttp://quay.example/1\n")
              .channels.size() == 1);
}
