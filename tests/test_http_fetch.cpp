// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/http_fetch.hpp"
#include "one_answer_server.hpp"
#include "test_framework.hpp"

#include <string>
#include <utility>
#include <vector>
#include <zlib.h>

using namespace macha;
using namespace macha::test;

namespace {

std::string gzipped(std::string_view text) {
    z_stream stream{};
    REQUIRE(deflateInit2(&stream, 6, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY) == Z_OK);
    std::string out(deflateBound(&stream, text.size()) + 32, '\0');
    stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(text.data()));
    stream.avail_in = static_cast<uInt>(text.size());
    stream.next_out = reinterpret_cast<Bytef*>(out.data());
    stream.avail_out = static_cast<uInt>(out.size());
    REQUIRE(deflate(&stream, Z_FINISH) == Z_STREAM_END);
    out.resize(stream.total_out);
    deflateEnd(&stream);
    return out;
}

// The words of the error, or nothing.
template <class Work> std::string refusal(Work&& work) {
    try {
        work();
    } catch (const HttpFetchError& e) {
        return e.what();
    }
    return {};
}

std::string unpacked(std::string_view bytes, size_t piece, uint64_t max = 1 << 20) {
    std::string out;
    GunzipStream stream(max, [&](std::string_view part) { out += part; });
    for (size_t at = 0; at < bytes.size(); at += piece)
        stream.feed(bytes.substr(at, piece));
    stream.finish();
    return out;
}

} // namespace

MACHA_FAST_TEST("live_fetch", test_a_document_is_asked_for_again_only_if_changed) {
    OneAnswerServer server(
        {answer("302 Found", "Location: /list\r\nETag: \"moved\"\r\n", "elsewhere"),
         answer("200 OK", "ETag: \"tide\"\r\nlast-modified: Thu, 24 Dec 2026 12:00:00 GMT\r\n",
                "a list"),
         answer("304 Not Modified", "", "")});
    CurlHttpFetcher fetcher;
    std::string body;
    const auto take = [&](std::string_view part) { body += part; };
    HttpFetchRequest request{
        server.url + "/moved", {{"Referer", "https://quay.example/"}}, {}, 100};
    const auto first = fetcher.fetch(request, take);
    CHECK(first.changed);
    CHECK(body == "a list");
    CHECK(first.validators.etag == "\"tide\"");
    CHECK(first.validators.last_modified == "Thu, 24 Dec 2026 12:00:00 GMT");
    request.known = first.validators;
    const auto second = fetcher.fetch(request, take);
    CHECK(!second.changed);
    CHECK(second.validators == first.validators);
    CHECK(body == "a list");
    server.join();
    REQUIRE(server.asked.size() == 3);
    CHECK(server.asked[1].starts_with("GET /list "));
    CHECK(server.asked[1].find("Referer: https://quay.example/\r\n") != std::string::npos);
    CHECK(server.asked[1].find("If-None-Match") == std::string::npos);
    CHECK(server.asked[2].find("If-None-Match: \"tide\"\r\n") != std::string::npos);
    CHECK(server.asked[2].find("If-Modified-Since: Thu, 24 Dec 2026 12:00:00 GMT\r\n") !=
          std::string::npos);
}

MACHA_FAST_TEST("live_fetch", test_a_redirects_etag_is_not_the_documents) {
    OneAnswerServer server({answer("302 Found", "Location: /list\r\nETag: \"moved\"\r\n", ""),
                            answer("200 OK", "", "a list")});
    CurlHttpFetcher fetcher;
    const auto got = fetcher.fetch({server.url, {}, {}, 100}, [](std::string_view) {});
    CHECK(got.changed);
    CHECK(got.validators == HttpValidators{});
}

MACHA_FAST_TEST("live_fetch", test_any_other_answer_is_an_error_without_the_address) {
    OneAnswerServer server({answer("403 Forbidden", "", "a page"),
                            answer("304 Not Modified", "", ""), answer("200 OK", "", "eleven byte"),
                            "HTTP/1.1 200 OK\r\nContent-Length: 9\r\n\r\nshort"});
    CurlHttpFetcher fetcher;
    std::string body;
    const auto ask = [&](uint64_t max) {
        return refusal([&] {
            (void)fetcher.fetch({server.url + "/?password=quay", {}, {}, max},
                                [&](std::string_view part) { body += part; });
        });
    };
    CHECK(ask(100) == "the server answered 403");
    CHECK(ask(100) == "the server answered 304"); // which was not asked for
    CHECK(ask(10) == "the document is too large");
    CHECK(body.empty());
    const auto cut = ask(100);
    CHECK(!cut.empty());
    CHECK(cut.find("password") == std::string::npos);
    CHECK(!refusal([&] {
               (void)fetcher.fetch({server.url, {{"Referer", "a\r\nHost: b"}}, {}, 100}, {});
           }).empty());
    CHECK(!refusal([&] { (void)fetcher.fetch({"file:///etc/passwd", {}, {}, 100}, {}); }).empty());
}

MACHA_FAST_TEST("live_fetch", test_what_the_reader_throws_comes_through) {
    OneAnswerServer server({answer("200 OK", "", "a list")});
    CurlHttpFetcher fetcher;
    bool through = false;
    try {
        (void)fetcher.fetch({server.url, {}, {}, 100},
                            [](std::string_view) { throw std::out_of_range("the reader's"); });
    } catch (const std::out_of_range&) {
        through = true;
    }
    CHECK(through);
}

MACHA_FAST_TEST("live_fetch", test_a_gzip_file_is_unpacked_whatever_its_pieces) {
    const std::string text(200'000, 'q');
    const auto packed = gzipped(text);
    for (const size_t piece : {size_t{1}, size_t{3}, packed.size()}) {
        CHECK(unpacked(packed, piece) == text);
        CHECK(unpacked("<tv></tv>", piece) == "<tv></tv>");
        CHECK(unpacked(packed + gzipped("more"), piece) == text + "more");
        CHECK(unpacked(packed + std::string(8, '\0'), piece) == text);
    }
    CHECK(unpacked("", 1).empty());
    CHECK(unpacked("a", 1) == "a");
}

MACHA_FAST_TEST("live_fetch", test_a_bad_gzip_file_is_refused) {
    const std::string text(200'000, 'q');
    const auto packed = gzipped(text);
    CHECK(refusal([&] { (void)unpacked(packed, 64, text.size() - 1); }) ==
          "the document is too large");
    CHECK(unpacked(packed, 64, text.size()) == text);
    CHECK(refusal([&] { (void)unpacked(packed.substr(0, packed.size() - 4), 64); }) ==
          "it is a gzip file cut short");
    CHECK(refusal([&] { (void)unpacked("\x1f\x8b" + std::string(40, 'x'), 64); }) ==
          "it is a broken gzip file");
}
