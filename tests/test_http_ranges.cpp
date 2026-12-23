// SPDX-License-Identifier: GPL-3.0-or-later
// The Range header against RFC 9110 section 14, and the 200, 206, multipart
// and 416 responses built from it, without a socket.
#include "test_backend_support.hpp"

using namespace macha;
using namespace macha::test_support;

namespace {

HttpRequest with_range(std::optional<std::string> value) {
    HttpRequest request;
    request.method = "GET";
    request.path = "/content";
    if (value)
        request.headers["range"] = std::move(*value);
    return request;
}

// Byte i of the body is 'a' + i, so a part's bytes name their offsets.
class LetterBody final : public HttpBodySource {
    uint64_t base_;
    uint64_t size_;
    uint64_t short_after_;

  public:
    LetterBody(uint64_t base, uint64_t size, uint64_t short_after = UINT64_MAX)
        : base_(base), size_(size), short_after_(short_after) {}
    uint64_t size() const override {
        return size_;
    }
    size_t read(uint64_t offset, std::span<uint8_t> destination) override {
        const auto limit = std::min(size_, short_after_);
        if (offset >= limit)
            return 0;
        const auto n = static_cast<size_t>(std::min<uint64_t>(destination.size(), limit - offset));
        for (size_t i = 0; i < n; ++i)
            destination[i] = static_cast<uint8_t>('a' + base_ + offset + i);
        return n;
    }
};

HttpResponse respond(std::optional<std::string> range, uint64_t size = 10,
                     uint64_t short_after = UINT64_MAX,
                     const Entropy& entropy = counting_entropy()) {
    return ranged_response(
        with_range(std::move(range)), size, "text/plain",
        [short_after](uint64_t offset, uint64_t length) {
            return std::make_shared<LetterBody>(offset, length, short_after);
        },
        entropy);
}

// The whole stream, read `step` bytes at a time.
std::string read_all(HttpBodySource& body, size_t step) {
    std::string out;
    std::vector<uint8_t> chunk(step);
    while (out.size() < body.size()) {
        const auto n = body.read(out.size(), chunk);
        if (!n)
            break;
        out.append(chunk.begin(), chunk.begin() + static_cast<std::ptrdiff_t>(n));
    }
    return out;
}

bool is_whole(const RangeRequest& range) {
    return range.ranges.empty() && !range.unsatisfiable;
}

std::vector<std::pair<uint64_t, uint64_t>> spans(const RangeRequest& range) {
    std::vector<std::pair<uint64_t, uint64_t>> out;
    for (const auto& part : range.ranges)
        out.emplace_back(part.offset, part.length);
    return out;
}

using Spans = std::vector<std::pair<uint64_t, uint64_t>>;

} // namespace

MACHA_FAST_TEST("http_ranges", test_a_range_header_reads_as_rfc_9110_says) {
    // No header, or an empty body: the whole body.
    CHECK(is_whole(parse_range(with_range({}), 10)));
    CHECK(is_whole(parse_range(with_range("bytes=0-3"), 0)));

    // One range: first-last, first- to the end, a suffix, and a last past the end.
    CHECK((spans(parse_range(with_range("bytes=0-3"), 10)) == Spans{{0, 4}}));
    CHECK((spans(parse_range(with_range("bytes=5-"), 10)) == Spans{{5, 5}}));
    CHECK((spans(parse_range(with_range("bytes=-4"), 10)) == Spans{{6, 4}}));
    CHECK((spans(parse_range(with_range("bytes=-40"), 10)) == Spans{{0, 10}}));
    CHECK((spans(parse_range(with_range("bytes=8-40"), 10)) == Spans{{8, 2}}));
    CHECK(
        (spans(parse_range(with_range("bytes=0-99999999999999999999999"), 10)) == Spans{{0, 10}}));
    // The unit is case-insensitive; whitespace around the unit and list members is allowed.
    CHECK((spans(parse_range(with_range("BYTES=1-1"), 10)) == Spans{{1, 1}}));
    CHECK((spans(parse_range(with_range(" bytes = 1-2 ,\t5-6 "), 10)) == Spans{{1, 2}, {5, 2}}));
    // Empty list members are skipped.
    CHECK((spans(parse_range(with_range("bytes=, ,0-1,,"), 10)) == Spans{{0, 2}}));
}

MACHA_FAST_TEST("http_ranges", test_several_ranges_are_ordered_and_merged) {
    CHECK((spans(parse_range(with_range("bytes=0-1,4-5"), 10)) == Spans{{0, 2}, {4, 2}}));
    CHECK((spans(parse_range(with_range("bytes=8-9,0-1"), 10)) == Spans{{0, 2}, {8, 2}}));
    // Overlapping and adjacent ranges become one.
    CHECK((spans(parse_range(with_range("bytes=0-2,1-5"), 10)) == Spans{{0, 6}}));
    CHECK((spans(parse_range(with_range("bytes=5-9,0-4"), 10)) == Spans{{0, 10}}));
    CHECK((spans(parse_range(with_range("bytes=2-3,0-9,-1"), 10)) == Spans{{0, 10}}));
    // An unsatisfiable member is dropped when another is satisfiable.
    CHECK((spans(parse_range(with_range("bytes=100-,0-1"), 10)) == Spans{{0, 2}}));
    CHECK((spans(parse_range(with_range("bytes=-0,0-1"), 10)) == Spans{{0, 2}}));
}

MACHA_FAST_TEST("http_ranges", test_a_header_this_server_cannot_read_is_ignored) {
    // RFC 9110: an unknown unit or a syntactically invalid range set is ignored.
    for (const char* value :
         {"items=0-1", "bytes 0-1", "bytes=", "bytes=,", "bytes=abc", "bytes=1", "bytes=-",
          "bytes=5-2", "bytes=1-2-3", "bytes=+1-2", "bytes=0-1,x", "bytes=0x1-2", "bytes=1 -2"})
        CHECK(is_whole(parse_range(with_range(value), 10)));

    // More members than the cap: ignored rather than served as many tiny parts.
    std::string many = "bytes=0-0";
    for (size_t i = 1; i < kMaxRangeSpecs; ++i)
        many += "," + std::to_string(i % 10) + "-" + std::to_string(i % 10);
    CHECK((spans(parse_range(with_range(many), 10)) == Spans{{0, 10}}));
    CHECK(is_whole(parse_range(with_range(many + ",0-0"), 10)));
}

MACHA_FAST_TEST("http_ranges", test_a_valid_range_set_with_nothing_satisfiable_is_unsatisfiable) {
    for (const char* value : {"bytes=10-", "bytes=10-20", "bytes=-0", "bytes=10-,20-30,-0",
                              "bytes=99999999999999999999999-"}) {
        const auto range = parse_range(with_range(value), 10);
        CHECK(range.unsatisfiable);
        CHECK(range.ranges.empty());
    }
}

MACHA_FAST_TEST("http_ranges", test_the_response_matches_what_was_asked) {
    auto whole = respond({});
    CHECK(whole.status == 200);
    CHECK(whole.content_type == "text/plain");
    CHECK(whole.headers.at("Accept-Ranges") == "bytes");
    CHECK(!whole.headers.contains("Content-Range"));
    REQUIRE(whole.stream);
    CHECK(read_all(*whole.stream, 4) == "abcdefghij");

    // An ignored header is the whole body too, never a 416.
    CHECK(respond("bytes=0-1,x").status == 200);
    CHECK(respond("items=0-1").status == 200);

    auto one = respond("bytes=2-4");
    CHECK(one.status == 206);
    CHECK(one.content_type == "text/plain");
    CHECK(one.headers.at("Content-Range") == "bytes 2-4/10");
    REQUIRE(one.stream);
    CHECK(read_all(*one.stream, 64) == "cde");

    // Ranges that merge into one are a single part.
    auto merged = respond("bytes=0-2,3-4");
    CHECK(merged.status == 206);
    CHECK(merged.headers.at("Content-Range") == "bytes 0-4/10");

    auto refused = respond("bytes=10-");
    CHECK(refused.status == 416);
    CHECK(refused.headers.at("Content-Range") == "bytes */10");
    CHECK(std::string(refused.body.begin(), refused.body.end()).find("\"bad_range\"") !=
          std::string::npos);
}

MACHA_FAST_TEST("http_ranges", test_several_ranges_are_served_as_multipart_byteranges) {
    auto response = respond("bytes=4-5,0-1,-1");
    CHECK(response.status == 206);
    CHECK(!response.headers.contains("Content-Range"));
    const std::string prefix = "multipart/byteranges; boundary=";
    REQUIRE(response.content_type.starts_with(prefix));
    const auto boundary = response.content_type.substr(prefix.size());
    CHECK(boundary.size() > 16);

    const auto part = [&](const std::string& range, const std::string& bytes) {
        return "--" + boundary + "\r\nContent-Type: text/plain\r\nContent-Range: bytes " + range +
               "/10\r\n\r\n" + bytes;
    };
    const auto expected = part("0-1", "ab") + "\r\n" + part("4-5", "ef") + "\r\n" +
                          part("9-9", "j") + "\r\n--" + boundary + "--\r\n";
    REQUIRE(response.stream);
    CHECK(response.content_length() == expected.size());
    // Any read size gives the same bytes, across part boundaries.
    for (const size_t step : {size_t{1}, size_t{3}, size_t{7}, size_t{64}, expected.size()})
        CHECK(read_all(*response.stream, step) == expected);
    // A read from inside the body, as a resumed send makes.
    std::vector<uint8_t> tail(9);
    REQUIRE(response.stream->read(expected.size() - 9, tail) == 9);
    CHECK(std::string(tail.begin(), tail.end()) == expected.substr(expected.size() - 9));
    CHECK(response.stream->read(expected.size(), tail) == 0);
}

MACHA_FAST_TEST("http_ranges", test_the_multipart_boundary_cannot_be_foreseen) {
    // A boundary the body can contain breaks the parts apart where it appears, and
    // anyone who can foresee it can put it in a file. Each response draws its own.
    const auto entropy = counting_entropy();
    const auto first = respond("bytes=4-5,0-1,-1", 10, UINT64_MAX, entropy);
    const auto second = respond("bytes=4-5,0-1,-1", 10, UINT64_MAX, entropy);
    CHECK(first.status == 206);
    CHECK(first.content_type ==
          "multipart/byteranges; boundary=macha-byteranges-000102030405060708090a0b0c0d0e0f");
    CHECK(second.content_type ==
          "multipart/byteranges; boundary=macha-byteranges-101112131415161718191a1b1c1d1e1f");
}

MACHA_FAST_TEST("http_ranges", test_a_short_entropy_draw_is_refused) {
    const Entropy short_draw = [](size_t) { return Bytes(15); };
    bool refused = false;
    try {
        respond("bytes=0-1,4-5", 10, UINT64_MAX, short_draw);
    } catch (const std::runtime_error&) {
        refused = true;
    }
    CHECK(refused);
    // A single range needs no boundary, so draws nothing.
    CHECK(respond("bytes=0-1", 10, UINT64_MAX, short_draw).status == 206);
}

MACHA_FAST_TEST("http_ranges", test_a_short_part_read_ends_the_multipart_read_there) {
    // Each part's source fails after its first byte: the read stops inside the
    // first part instead of placing later bytes at the wrong offsets.
    auto response = respond("bytes=0-1,4-5", 10, 1);
    REQUIRE(response.stream);
    std::vector<uint8_t> all(response.content_length());
    const auto n = response.stream->read(0, all);
    const std::string got(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(n));
    CHECK(got.ends_with("\r\n\r\na"));
    CHECK(got.find("4-5") == std::string::npos);
}
