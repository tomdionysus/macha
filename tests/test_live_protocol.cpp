// SPDX-License-Identifier: GPL-3.0-or-later
#include "json.hpp"
#include "live/live_protocol.hpp"
#include "test_framework.hpp"

#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace macha;

namespace {

bool refused(const std::string& line) {
    try {
        (void)parse_live_message(line);
    } catch (const LiveProtocolError&) {
        return true;
    }
    return false;
}

template <class Message> Message read(const std::string& line) {
    return std::get<Message>(parse_live_message(line));
}

std::string stream_line(const std::string& url, const std::string& headers = "{}") {
    return R"({"type":"stream","request":1,"url":")" + url + R"(","headers":)" + headers + "}";
}

std::string named(size_t bytes) {
    return R"({"type":"hello","version":1,"name":")" + std::string(bytes, 'n') + "\"}";
}

// `count` entries of `entry`, each '#' in it replaced by the entry's number.
std::string repeated(size_t count, std::string_view entry) {
    std::string out;
    for (size_t i = 0; i < count; ++i) {
        if (i)
            out += ',';
        for (const char c : entry)
            c == '#' ? out += std::to_string(i) : out += c;
    }
    return out;
}

} // namespace

MACHA_FAST_TEST("live_protocol", test_a_hello_names_the_plugin_and_its_version) {
    CHECK(read<LiveHello>(R"({"type":"hello","version":1,"name":"Harbour"})").name == "Harbour");
    CHECK(refused(R"({"type":"hello","version":2,"name":"Harbour"})"));
    CHECK(refused(R"({"type":"hello","name":"Harbour"})"));
    CHECK(refused(R"({"type":"hello","version":1})"));
}

MACHA_FAST_TEST("live_protocol", test_channels_are_read_in_the_plugins_order) {
    const auto update = read<LiveChannelsUpdate>(
        R"({"type":"channels","channels":[)"
        R"({"id":"b","name":"Quay Two","number":"5.1","group":"Sport","logo":"https://a.example/2.png"},)"
        R"({"id":"a","name":"Quay One","number":null,"later":true}]})");
    CHECK(update.channels ==
          (std::vector<LiveChannel>{{"b", "Quay Two", "5.1", "Sport", "https://a.example/2.png"},
                                    {"a", "Quay One", "", "", ""}}));
    CHECK(read<LiveChannelsUpdate>(R"({"type":"channels","channels":[]})").channels.empty());
}

MACHA_FAST_TEST("live_protocol", test_channels_that_cannot_be_told_apart_are_refused) {
    CHECK(
        refused(R"({"type":"channels","channels":[{"id":"a","name":"X"},{"id":"a","name":"Y"}]})"));
    CHECK(refused(R"({"type":"channels","channels":[{"name":"X"}]})"));
    CHECK(refused(R"({"type":"channels","channels":[{"id":"a"}]})"));
    CHECK(refused(R"({"type":"channels","channels":[7]})"));
    CHECK(refused(R"({"type":"channels","channels":{}})"));
    CHECK(refused(R"({"type":"channels"})"));
}

MACHA_FAST_TEST("live_protocol", test_a_guide_is_put_in_order_of_start) {
    const auto update = read<LiveGuideUpdate>(
        R"({"type":"guide","channel":"a","programmes":[)"
        R"({"start_unix_ms":2000,"end_unix_ms":3000,"title":"Evening Tide"},)"
        R"({"start_unix_ms":1000,"end_unix_ms":2000,"title":"Morning Tide","description":"Boats.",)"
        R"("category":"Sport","artwork":"http://a.example/m.jpg"}]})");
    CHECK(update.channel == "a");
    CHECK(update.programmes ==
          (std::vector<LiveProgramme>{
              {1000, 2000, "Morning Tide", "Boats.", "Sport", "http://a.example/m.jpg"},
              {2000, 3000, "Evening Tide", "", "", ""}}));
}

MACHA_FAST_TEST("live_protocol", test_a_programme_says_what_the_plugin_knows_of_it) {
    const auto with = [](const std::string& rest) {
        return R"({"type":"guide","channel":"a","programmes":[{"start_unix_ms":1,"end_unix_ms":2,)"
               R"("title":"T")" +
               rest + "}]}";
    };
    const auto full = read<LiveGuideUpdate>(
        with(R"(,"id":"p1","subtitle":"Low Water","episode":"S2 E5","live":true,"repeat":false)"));
    CHECK(full.programmes == (std::vector<LiveProgramme>{{1, 2, "T", "", "", "", "p1", "Low Water",
                                                          "S2 E5", true, false}}));
    const auto& read_in = full.programmes.at(0);
    CHECK(read_in.id == "p1");
    CHECK(read_in.subtitle == "Low Water");
    CHECK(read_in.episode == "S2 E5");
    CHECK(read_in.live == true);
    CHECK(read_in.repeat == false);
    const auto bare = read<LiveGuideUpdate>(with(R"(,"live":null)"));
    CHECK(!bare.programmes.at(0).live.has_value());
    CHECK(!bare.programmes.at(0).repeat.has_value());
    CHECK(refused(with(R"(,"live":1)")));
    CHECK(refused(with(R"(,"repeat":"yes")")));
}

MACHA_FAST_TEST("live_protocol", test_a_programme_must_end_after_it_starts) {
    const auto with = [](const std::string& times) {
        return R"({"type":"guide","channel":"a","programmes":[{"title":"T",)" + times + "}]}";
    };
    CHECK(!refused(with(R"("start_unix_ms":5,"end_unix_ms":6)")));
    CHECK(refused(with(R"("start_unix_ms":5,"end_unix_ms":5)")));
    CHECK(refused(with(R"("start_unix_ms":5)")));
    CHECK(refused(with(R"("start_unix_ms":-5,"end_unix_ms":6)")));
    CHECK(refused(with(R"("start_unix_ms":1.5,"end_unix_ms":6)")));
    CHECK(refused(with(R"("start_unix_ms":5,"end_unix_ms":9223372036854775808)")));
}

MACHA_FAST_TEST("live_protocol", test_a_graphic_is_one_text_or_one_image) {
    const auto with = [](const std::string& rest) {
        return R"({"type":"graphics","channel":"a","graphics":[{"id":"g","kind":"score")" + rest +
               "}]}";
    };
    const auto text = read<LiveGraphicsUpdate>(with(R"(,"text":"2 - 1","end_unix_ms":9)"));
    CHECK(text.channel == "a");
    CHECK(text.graphics == (std::vector<LiveGraphic>{{"g", "score", "2 - 1", "", {}, 9}}));
    const auto image = read<LiveGraphicsUpdate>(with(R"(,"image":"https://a.example/t.png")"));
    CHECK(image.graphics.at(0).image_url == "https://a.example/t.png");
    CHECK(refused(with("")));
    CHECK(refused(with(R"(,"text":"2 - 1","image":"https://a.example/t.png")")));
    CHECK(refused(with(R"(,"text":"2 - 1","start_unix_ms":9,"end_unix_ms":9)")));
    CHECK(refused(R"({"type":"graphics","channel":"a","graphics":[)"
                  R"({"id":"g","kind":"k","text":"1"},{"id":"g","kind":"k","text":"2"}]})"));
}

MACHA_FAST_TEST("live_protocol", test_an_open_is_answered_by_a_stream_or_a_reason) {
    const auto opened =
        read<LiveStreamOpened>(stream_line("https://a.example/live.m3u8", R"({"Referer":"x y"})"));
    CHECK(opened.request == 1);
    CHECK(opened.url == "https://a.example/live.m3u8");
    CHECK(opened.headers == (std::map<std::string, std::string>{{"Referer", "x y"}}));
    const auto no = read<LiveStreamRefused>(R"({"type":"refused","request":7,"reason":"off air"})");
    CHECK(no.request == 7);
    CHECK(no.reason == "off air");
    CHECK(refused(R"({"type":"stream","url":"https://a.example/x"})"));
    CHECK(refused(R"({"type":"refused","request":7})"));
}

MACHA_FAST_TEST("live_protocol", test_a_stream_is_only_ever_a_network_address) {
    for (const auto* url : {"http://a.example/x", "HTTPS://a.example/x", "srt://a.example:9000",
                            "rtmp://a.example/app", "rtmps://a.example/app"})
        CHECK(!refused(stream_line(url)));
    for (const auto* url :
         {"file:///etc/shadow", "/etc/shadow", "concat:http://a.example/x", "pipe://0",
          "subfile,,start,0,end,0,,://etc/shadow", "http://", "://a.example", "",
          "http://a.example/x y", "http://a.example/x\\r\\nHost: b", "http://a.example/\\u007f"})
        CHECK(refused(stream_line(url)));
    // An image is fetched over HTTP alone.
    CHECK(refused(
        R"({"type":"channels","channels":[{"id":"a","name":"X","logo":"file:///etc/shadow"}]})"));
    CHECK(refused(
        R"({"type":"channels","channels":[{"id":"a","name":"X","logo":"srt://a.example"}]})"));
}

MACHA_FAST_TEST("live_protocol", test_a_header_cannot_carry_another) {
    const std::string url = "http://a.example/x";
    CHECK(refused(stream_line(url, R"({"X":"a\r\nHost: b"})")));
    CHECK(refused(stream_line(url, R"({"X: a\r\nHost":"b"})")));
    CHECK(refused(stream_line(url, R"({"":"b"})")));
    CHECK(refused(stream_line(url, R"({"X":7})")));
    CHECK(refused(stream_line(url, "[]")));
    CHECK(!refused(stream_line(url, "{" + repeated(live_headers_max, R"("h#":"v")") + "}")));
    CHECK(refused(stream_line(url, "{" + repeated(live_headers_max + 1, R"("h#":"v")") + "}")));
}

MACHA_FAST_TEST("live_protocol", test_every_list_and_text_is_bounded) {
    CHECK(!refused(named(live_name_max_bytes)));
    CHECK(refused(named(live_name_max_bytes + 1)));
    const auto channels = [](size_t count) {
        return R"({"type":"channels","channels":[)" + repeated(count, R"({"id":"#","name":"n"})") +
               "]}";
    };
    CHECK(!refused(channels(live_channels_max)));
    CHECK(refused(channels(live_channels_max + 1)));
    const auto guide = [](size_t count) {
        return R"({"type":"guide","channel":"a","programmes":[)" +
               repeated(count, R"({"start_unix_ms":1,"end_unix_ms":2,"title":"t"})") + "]}";
    };
    CHECK(!refused(guide(live_programmes_max)));
    CHECK(refused(guide(live_programmes_max + 1)));
    const auto graphics = [](size_t count) {
        return R"({"type":"graphics","channel":"a","graphics":[)" +
               repeated(count, R"({"id":"#","kind":"k","text":"t"})") + "]}";
    };
    CHECK(!refused(graphics(live_graphics_max)));
    CHECK(refused(graphics(live_graphics_max + 1)));
    // Spaces are no part of a message, yet they count.
    const auto hello = named(1);
    CHECK(!refused(hello + std::string(live_line_max_bytes - hello.size(), ' ')));
    CHECK(refused(hello + std::string(live_line_max_bytes - hello.size() + 1, ' ')));
}

MACHA_FAST_TEST("live_protocol", test_what_is_no_message_is_refused) {
    for (const auto* line : {"", "[]", "7", "{", R"({"name":"x"})", R"({"type":7})",
                             R"({"type":"open","request":1,"channel":"a"})"})
        CHECK(refused(line));
    CHECK(refused("{\"type\":\"hello\",\"version\":1,\"name\":\"\xff\"}"));
}

MACHA_FAST_TEST("live_protocol", test_a_plugin_can_make_its_words_fit) {
    CHECK(live_fitting_text("tides", 5) == "tides");
    CHECK(live_fitting_text("tides", 4) == "tide");
    // A character of two bytes is kept whole or left out.
    CHECK(live_fitting_text("caf\xC3\xA9", 5) == "caf\xC3\xA9");
    CHECK(live_fitting_text("caf\xC3\xA9", 4) == "caf");
    CHECK(live_fitting_text("a\xE9z", 16) == "a\xEF\xBF\xBDz");
    CHECK(live_fitting_text("a\xE9z", 3) == "a");
    CHECK(live_stream_url("RTMP://quay.example/a"));
    CHECK(!live_image_url("rtmp://quay.example/a"));
    CHECK(live_image_url("https://quay.example/a.png"));
    CHECK(!live_stream_url("file:///etc/passwd"));
    CHECK(!live_stream_url("https://quay.example/a b"));
}

MACHA_FAST_TEST("live_protocol", test_what_macha_says_is_one_line_of_json) {
    const auto line_of = [](const std::string& line) {
        REQUIRE(line.find('\n') == line.size() - 1);
        return Json::parse(line);
    };
    const auto hello = line_of(live_hello_line({{"list", "a\nb"}}));
    CHECK(hello.find("type")->asString() == "hello");
    CHECK(hello.find("version")->asUInt64() == live_protocol_version);
    CHECK(hello.find("config")->find("list")->asString() == "a\nb");
    const auto open = line_of(live_open_line(3, "a\n\"b"));
    CHECK(open.find("type")->asString() == "open");
    CHECK(open.find("request")->asUInt64() == 3);
    CHECK(open.find("channel")->asString() == "a\n\"b");
    const auto close = line_of(live_close_line(3));
    CHECK(close.find("type")->asString() == "close");
    CHECK(close.find("request")->asUInt64() == 3);
}
