// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/http_source.hpp"
#include "live/live_protocol.hpp"
#include "live/posix_plugin_process.hpp"
#include "one_answer_server.hpp"
#include "test_framework.hpp"

#include <chrono>
#include <map>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using namespace macha;
using namespace std::chrono_literals;

namespace {

constexpr int64_t noon = 1'798'113'600'000; // 2026-12-24 12:00 UTC
const std::string list_url = "http://source.test/list.m3u";
const std::string guide_url = "http://source.test/guide.xml";

// Serves what each address holds now, and answers "not modified" to its ETag.
class FakeFetcher final : public HttpFetcher {
  public:
    HttpFetchResult fetch(const HttpFetchRequest& request, const Body& body) override {
        asked.push_back(request);
        const auto found = held.find(request.url);
        if (found == held.end())
            throw HttpFetchError("the server answered 503");
        const HttpValidators validators{std::to_string(std::hash<std::string>{}(found->second)),
                                        {}};
        if (request.known == validators)
            return {false, validators};
        body(found->second);
        return {true, validators};
    }
    size_t count(const std::string& url) const {
        size_t out = 0;
        for (const auto& request : asked)
            out += request.url == url;
        return out;
    }
    std::map<std::string, std::string> held;
    std::vector<HttpFetchRequest> asked;
};

std::string channel(const std::string& id, const std::string& name) {
    return "#EXTINF:-1 tvg-id=\"" + id + "\"," + name + "\nhttp://source.test/" + id + ".ts\n";
}

std::string programme(const std::string& id, const std::string& day, const std::string& title) {
    return "<programme channel=\"" + id + "\" start=\"202612" + day +
           "130000 +0000\" stop=\"202612" + day + "140000 +0000\"><title>" + title +
           "</title></programme>";
}

std::string guide(const std::string& programmes) {
    return "<tv>" + programmes + "</tv>";
}

Json::Object config() {
    return {{"name", "Harbour"},
            {"channels", Json::Object{{"url", list_url}}},
            {"guide", Json::Object{{"url", guide_url}}}};
}

// A source and what it has said, each line read as Macha reads it.
struct Rig {
    explicit Rig(const Json::Object& with = config())
        : source(
              live_http_config(live_hello_line(with)), fetcher,
              [this](const std::string& line) {
                  REQUIRE(line.ends_with('\n'));
                  said.push_back(
                      parse_live_message(std::string_view(line).substr(0, line.size() - 1)));
              },
              [this](const std::string& what) { notes.push_back(what); }) {}

    // Moves on by `by`, refreshes, and gives how long until the next one.
    std::chrono::seconds after(std::chrono::seconds by) {
        said.clear();
        notes.clear();
        fetcher.asked.clear();
        passed += by;
        const auto next =
            source.refresh(start + passed, noon + std::chrono::milliseconds(passed).count());
        return std::chrono::duration_cast<std::chrono::seconds>(next - start - passed);
    }
    template <typename Message> std::vector<Message> all() const {
        std::vector<Message> out;
        for (const auto& message : said)
            if (const auto* one = std::get_if<Message>(&message))
                out.push_back(*one);
        return out;
    }

    FakeFetcher fetcher;
    std::vector<LiveMessage> said;
    std::vector<std::string> notes;
    LiveHttpSource source;
    LiveHttpSource::Clock::time_point start{LiveHttpSource::Clock::now()};
    std::chrono::seconds passed{};
};

std::string refused_line(const std::string& line) {
    try {
        (void)live_http_config(line);
    } catch (const LiveHttpConfigError& error) {
        return error.what();
    }
    return {};
}

std::string refused(const Json::Object& with) {
    return refused_line(live_hello_line(with));
}

} // namespace

MACHA_FAST_TEST("live_http_source", test_says_hello_channels_then_their_guide) {
    Rig rig;
    rig.fetcher.held[list_url] =
        "#EXTM3U\n" + channel("one", "Pier One") + channel("two", "Pier Two");
    rig.fetcher.held[guide_url] =
        guide(programme("one", "24", "Tides") + programme("other", "24", "Elsewhere"));
    rig.source.greet();
    REQUIRE(rig.said.size() == 1);
    CHECK(std::get<LiveHello>(rig.said[0]).name == "Harbour");

    CHECK(rig.after(0s) == 1h);
    REQUIRE(rig.said.size() == 2);
    const auto& channels = std::get<LiveChannelsUpdate>(rig.said[0]).channels;
    REQUIRE(channels.size() == 2);
    CHECK(channels[0].id == "one");
    CHECK(channels[1].name == "Pier Two");
    const auto& programmes = std::get<LiveGuideUpdate>(rig.said[1]);
    CHECK(programmes.channel == "one");
    REQUIRE(programmes.programmes.size() == 1);
    CHECK(programmes.programmes[0].title == "Tides");
    CHECK(programmes.programmes[0].start_unix_ms == noon + 3'600'000);
    CHECK(rig.notes.empty());
}

MACHA_FAST_TEST("live_http_source", test_says_what_the_guide_knows_of_a_programme) {
    Rig rig;
    rig.fetcher.held[list_url] = "#EXTM3U\n" + channel("one", "Pier One");
    rig.fetcher.held[guide_url] =
        guide("<programme channel=\"one\" start=\"20261224130000\" stop=\"20261224140000\">"
              "<title>Tides</title><sub-title>Low Water</sub-title><episode-num>6</episode-num>"
              "<live/><new/></programme>");
    (void)rig.after(0s);
    const auto guides = rig.all<LiveGuideUpdate>();
    REQUIRE(guides.size() == 1);
    REQUIRE(guides[0].programmes.size() == 1);
    const auto& said = guides[0].programmes[0];
    CHECK(said.subtitle == "Low Water");
    CHECK(said.episode == "6");
    CHECK(said.live == true);
    CHECK(said.repeat == false);
}

MACHA_FAST_TEST("live_http_source", test_says_again_only_what_changed) {
    Rig rig;
    rig.fetcher.held[list_url] =
        "#EXTM3U\n" + channel("one", "Pier One") + channel("two", "Pier Two");
    rig.fetcher.held[guide_url] =
        guide(programme("one", "28", "Tides") + programme("two", "28", "Nets"));
    rig.after(0s);

    rig.after(6h);
    CHECK(rig.fetcher.asked.size() == 2);
    CHECK(rig.said.empty());

    // Another text with the same channels in it.
    rig.fetcher.held[list_url] += "\n";
    rig.fetcher.held[guide_url] =
        guide(programme("one", "28", "Tides") + programme("two", "28", "Ropes"));
    rig.after(6h);
    REQUIRE(rig.said.size() == 1);
    CHECK(std::get<LiveGuideUpdate>(rig.said[0]).channel == "two");

    rig.fetcher.held[guide_url] = guide(programme("one", "28", "Tides"));
    rig.after(6h);
    REQUIRE(rig.said.size() == 1);
    CHECK(std::get<LiveGuideUpdate>(rig.said[0]).channel == "two");
    CHECK(std::get<LiveGuideUpdate>(rig.said[0]).programmes.empty());
}

MACHA_FAST_TEST("live_http_source", test_a_failed_read_keeps_what_is_held_and_is_tried_sooner) {
    Rig rig;
    const auto list = "#EXTM3U\n" + channel("one", "Pier One");
    rig.fetcher.held[list_url] = list;
    rig.fetcher.held[guide_url] = guide(programme("one", "28", "Tides"));
    rig.after(0s);
    rig.fetcher.held.erase(list_url);
    CHECK(rig.after(1h) == 60s);
    CHECK(rig.said.empty());
    REQUIRE(rig.notes.size() == 1);
    CHECK(rig.notes[0] == "the channel list was not read: the server answered 503");
    rig.source.hear(live_open_line(7, "one"));
    CHECK(rig.all<LiveStreamOpened>().size() == 1);

    CHECK(rig.after(60s) == 120s);
    // What is no list is a failed read too, and is not taken for the known copy.
    rig.fetcher.held[list_url] = "<html>Sign in</html>";
    CHECK(rig.after(120s) == 240s);
    CHECK(rig.after(240s) == 480s);
    CHECK(rig.after(480s) == 960s);
    CHECK(rig.after(960s) == 1920s);
    CHECK(rig.after(1920s) == 1h);
    CHECK(rig.said.empty());
    rig.fetcher.held[list_url] = list;
    rig.after(1h);
    CHECK(rig.notes.empty());
    CHECK(rig.said.empty());
    rig.fetcher.held.erase(list_url);
    CHECK(rig.after(1h) == 60s);
}

MACHA_FAST_TEST("live_http_source",
                test_a_new_channel_brings_its_guide_from_an_unchanged_document) {
    Rig rig;
    rig.fetcher.held[list_url] = "#EXTM3U\n" + channel("one", "Pier One");
    rig.fetcher.held[guide_url] =
        guide(programme("one", "28", "Tides") + programme("two", "28", "Nets"));
    rig.after(0s);
    rig.fetcher.held[list_url] = "#EXTM3U\n" + channel("two", "Pier Two");
    rig.after(1h);
    REQUIRE(rig.said.size() == 2);
    CHECK(std::get<LiveGuideUpdate>(rig.said[1]).channel == "two");
    // One that went and came back has lost its guide in Macha.
    rig.fetcher.held[list_url] = "#EXTM3U\n" + channel("one", "Pier One");
    rig.after(1h);
    REQUIRE(rig.said.size() == 2);
    CHECK(std::get<LiveGuideUpdate>(rig.said[1]).channel == "one");
}

MACHA_FAST_TEST("live_http_source",
                test_an_unchanged_guide_is_read_whole_each_day_for_its_later_days) {
    Rig rig;
    rig.fetcher.held[list_url] = "#EXTM3U\n" + channel("one", "Pier One");
    rig.fetcher.held[guide_url] =
        "<tv><programme channel=\"one\" start=\"20270101130000 +0000\" "
        "stop=\"20270101140000 +0000\"><title>Late</title></programme></tv>";
    rig.after(0s);
    CHECK(rig.all<LiveGuideUpdate>().empty());
    rig.after(23h);
    CHECK(rig.all<LiveGuideUpdate>().empty());
    rig.after(6h);
    REQUIRE(rig.all<LiveGuideUpdate>().size() == 1);
    CHECK(rig.all<LiveGuideUpdate>()[0].programmes[0].title == "Late");
}

MACHA_FAST_TEST("live_http_source", test_reads_the_guide_the_list_names_unless_one_is_configured) {
    const auto list =
        "#EXTM3U url-tvg=\"http://source.test/own.xml\"\n" + channel("one", "Pier One");
    {
        Rig rig;
        rig.fetcher.held[list_url] = list;
        rig.after(0s);
        CHECK(rig.fetcher.count(guide_url) == 1);
        CHECK(rig.fetcher.count("http://source.test/own.xml") == 0);
    }
    auto with = config();
    with.erase("guide");
    Rig rig(with);
    rig.fetcher.held[list_url] = list;
    rig.after(0s);
    CHECK(rig.fetcher.count("http://source.test/own.xml") == 1);
    rig.fetcher.held[list_url] = "#EXTM3U\n" + channel("one", "Pier One");
    rig.after(1h);
    CHECK(rig.fetcher.asked.size() == 1);
    CHECK(rig.notes.empty());
}

MACHA_FAST_TEST("live_http_source", test_answers_an_open_with_the_address_and_its_headers) {
    auto with = config();
    with["channels"] =
        Json::Object{{"url", list_url}, {"headers", Json::Object{{"Cookie", "list"}}}};
    with["streams"] =
        Json::Object{{"headers", Json::Object{{"user-agent", "Mine"}, {"Cookie", "stream"}}}};
    Rig rig(with);
    rig.fetcher.held[list_url] = "#EXTM3U\n#EXTINF:-1 tvg-id=\"one\",Pier One\n"
                                 "#EXTVLCOPT:http-user-agent=Theirs\n"
                                 "#EXTVLCOPT:http-referrer=http://source.test/\n"
                                 "http://source.test/one.ts\n";
    rig.after(0s);
    CHECK(rig.fetcher.asked.at(0).headers.at("Cookie") == "list");
    CHECK(rig.fetcher.asked.at(1).headers.empty());
    rig.said.clear();
    rig.source.hear(live_open_line(3, "one"));
    rig.source.hear(live_open_line(4, "gone"));
    rig.source.hear(live_close_line(3));
    REQUIRE(rig.said.size() == 2);
    const auto& opened = std::get<LiveStreamOpened>(rig.said[0]);
    CHECK(opened.request == 3);
    CHECK(opened.url == "http://source.test/one.ts");
    const std::map<std::string, std::string> headers{
        {"Cookie", "stream"}, {"Referer", "http://source.test/"}, {"user-agent", "Mine"}};
    CHECK(opened.headers == headers);
    CHECK(std::get<LiveStreamRefused>(rig.said[1]).request == 4);
}

MACHA_FAST_TEST("live_http_source", test_a_list_too_long_for_a_line_goes_without_its_logos) {
    Rig rig;
    std::string list = "#EXTM3U\n";
    const std::string logo = "http://source.test/" + std::string(2000, 'l');
    for (int i = 0; i < 5000; ++i)
        list += "#EXTINF:-1 tvg-logo=\"" + logo + "\",Pier " + std::to_string(i) +
                "\nhttp://source.test/" + std::to_string(i) + "\n";
    rig.fetcher.held[list_url] = list;
    rig.after(0s);
    REQUIRE(rig.all<LiveChannelsUpdate>().size() == 1);
    const auto channels = rig.all<LiveChannelsUpdate>()[0].channels;
    CHECK(channels.size() == 5000);
    CHECK(channels[0].logo_url.empty());
}

MACHA_FAST_TEST("live_http_source", test_refuses_a_configuration_it_cannot_use) {
    CHECK(refused(config()).empty());
    CHECK(refused({}) == "name is not a name");
    CHECK(refused({{"name", "Harbour"}}) == "channels.url is missing");
    auto with = config();
    with["guide"] = Json::Object{{"url", "file:///secret"}};
    CHECK(refused(with) == "guide.url is not an http or https address");
    with["guide"] = Json::Object{{"refresh_seconds", uint64_t{59}}};
    CHECK(refused(with) == "guide.refresh_seconds is not from 60 to 604800");
    with["guide"] = "secret";
    CHECK(refused(with) == "guide is not an object");
    with = config();
    with["streams"] = Json::Object{{"headers", Json::Object{{"Cookie", "secret\r\nHost: x"}}}};
    CHECK(refused(with) == "streams headers has a value that is not a header's");
    CHECK(refused_line("{\"type\":\"hello\",\"version\":2,\"config\":{}}") ==
          "version is not one this plugin speaks");
    CHECK(refused_line(live_open_line(1, "one")) == "hello is not the first message");
    CHECK(refused_line("hello") == "hello is not JSON");
}

MACHA_FAST_TEST("live_http_source", test_the_program_serves_a_source_and_ends_with_its_connection) {
    test::OneAnswerServer server(
        {test::answer("200 OK", "", "#EXTM3U\n" + channel("one", "Pier One")),
         test::answer("404 Not Found", "", "")});
    PosixPluginProcess plugin({MACHA_LIVE_HTTP}, {});
    REQUIRE(!plugin.start());
    std::string text;
    const auto next = [&]() -> LiveMessage {
        for (;;) {
            if (const auto end = text.find('\n'); end != std::string::npos) {
                const auto line = text.substr(0, end);
                text.erase(0, end + 1);
                return parse_live_message(line);
            }
            const auto read = plugin.read(20s);
            REQUIRE(read.event == PluginProcess::Event::output);
            text += read.text;
        }
    };
    REQUIRE(
        plugin.write(live_hello_line({{"name", "Harbour"},
                                      {"channels", Json::Object{{"url", server.url + "/list"}}},
                                      {"guide", Json::Object{{"url", server.url + "/guide"}}}})));
    CHECK(std::get<LiveHello>(next()).name == "Harbour");
    CHECK(std::get<LiveChannelsUpdate>(next()).channels.at(0).id == "one");
    REQUIRE(plugin.write(live_open_line(9, "one")));
    const auto opened = std::get<LiveStreamOpened>(next());
    CHECK(opened.request == 9);
    CHECK(opened.url == "http://source.test/one.ts");
    // A line that is not Macha's ends it, and it says why.
    REQUIRE(plugin.write("{\"type\":\"open\"}\n"));
    const auto last = plugin.read(20s);
    CHECK(last.event == PluginProcess::Event::ended);
    CHECK(last.text.find("macha-live-http: an open without its request") != std::string::npos);
    plugin.stop();
}

MACHA_FAST_TEST("live_http_source", test_the_program_says_why_it_refuses_a_configuration) {
    PosixPluginProcess plugin({MACHA_LIVE_HTTP}, {});
    REQUIRE(!plugin.start());
    REQUIRE(plugin.write(live_hello_line({})));
    const auto last = plugin.read(20s);
    CHECK(last.event == PluginProcess::Event::ended);
    CHECK(last.text.find("macha-live-http: name is not a name") != std::string::npos);
    plugin.stop();
}
