// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/http_fetch.hpp"

#include <algorithm>
#include <array>
#include <curl/curl.h>
#include <exception>
#include <new>
#include <utility>
#include <zlib.h>

namespace macha {
namespace {

constexpr std::string_view gzip_magic = "\x1f\x8b";

struct Transfer {
    CURL* curl;
    const HttpFetcher::Body& body;
    uint64_t left;
    HttpValidators validators;
    std::exception_ptr thrown;
};

long status_of(CURL* curl) {
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    return status;
}

// No exception may cross curl: it is kept, and the transfer ended.
size_t take_body(char* bytes, size_t one, size_t count, void* self) noexcept {
    auto& transfer = *static_cast<Transfer*>(self);
    const auto size = one * count;
    try {
        if (status_of(transfer.curl) != 200)
            return size;
        if (size > transfer.left)
            throw HttpFetchError("the document is too large");
        transfer.left -= size;
        transfer.body({bytes, size});
        return size;
    } catch (...) {
        transfer.thrown = std::current_exception();
        return size == 0 ? 1 : 0;
    }
}

bool same_name(std::string_view a, std::string_view lower) {
    return std::ranges::equal(a, lower, [](char x, char y) {
        return (x >= 'A' && x <= 'Z' ? static_cast<char>(x - 'A' + 'a') : x) == y;
    });
}

size_t take_header(char* bytes, size_t one, size_t count, void* self) noexcept {
    auto& transfer = *static_cast<Transfer*>(self);
    const auto size = one * count;
    try {
        const std::string_view line(bytes, size);
        // A redirect's own headers come first, and are not the document's.
        if (line.starts_with("HTTP/")) {
            transfer.validators = {};
            return size;
        }
        const auto colon = line.find(':');
        if (colon == std::string_view::npos)
            return size;
        auto value = line.substr(colon + 1);
        const auto first = value.find_first_not_of(" \t\r\n");
        value = first == std::string_view::npos
                    ? std::string_view{}
                    : value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
        if (same_name(line.substr(0, colon), "etag"))
            transfer.validators.etag = value;
        else if (same_name(line.substr(0, colon), "last-modified"))
            transfer.validators.last_modified = value;
        return size;
    } catch (...) {
        transfer.thrown = std::current_exception();
        return 0;
    }
}

bool one_line(std::string_view text) {
    return text.find_first_of(std::string_view("\r\n\0", 3)) == std::string_view::npos;
}

} // namespace

CurlHttpFetcher::CurlHttpFetcher() {
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
        throw HttpFetchError("the HTTP library does not start");
}

CurlHttpFetcher::~CurlHttpFetcher() {
    curl_global_cleanup();
}

HttpFetchResult CurlHttpFetcher::fetch(const HttpFetchRequest& request, const Body& body) {
    const std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl(curl_easy_init(),
                                                                   curl_easy_cleanup);
    if (!curl)
        throw HttpFetchError("the HTTP library does not start");
    Transfer transfer{curl.get(), body, request.max_bytes, {}, {}};
    const auto set = [&](CURLoption option, auto value) {
        if (curl_easy_setopt(curl.get(), option, value) != CURLE_OK)
            throw HttpFetchError("the HTTP library refuses the request");
    };
    set(CURLOPT_URL, request.url.c_str());
#if LIBCURL_VERSION_NUM >= 0x075500
    set(CURLOPT_PROTOCOLS_STR, "http,https");
    set(CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
#else
    set(CURLOPT_PROTOCOLS, long{CURLPROTO_HTTP | CURLPROTO_HTTPS});
    set(CURLOPT_REDIR_PROTOCOLS, long{CURLPROTO_HTTP | CURLPROTO_HTTPS});
#endif
    set(CURLOPT_FOLLOWLOCATION, 1L);
    set(CURLOPT_MAXREDIRS, 5L);
    set(CURLOPT_NOSIGNAL, 1L);
    set(CURLOPT_CONNECTTIMEOUT_MS, 10'000L);
    // A large guide from a slow server is let finish, and a stalled one is not.
    set(CURLOPT_LOW_SPEED_LIMIT, 1L);
    set(CURLOPT_LOW_SPEED_TIME, 30L);
    set(CURLOPT_TIMEOUT_MS, 600'000L);
    set(CURLOPT_ACCEPT_ENCODING, ""); // all that the library can unpack
    set(CURLOPT_USERAGENT, "Macha");
    set(CURLOPT_WRITEFUNCTION, &take_body);
    set(CURLOPT_WRITEDATA, static_cast<void*>(&transfer));
    set(CURLOPT_HEADERFUNCTION, &take_header);
    set(CURLOPT_HEADERDATA, static_cast<void*>(&transfer));

    std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> lines(nullptr, curl_slist_free_all);
    const auto add = [&](std::string_view name, std::string_view value) {
        if (value.empty())
            return;
        if (!one_line(name) || !one_line(value))
            throw HttpFetchError("a header holds a line break");
        const auto line = std::string(name) + ": " + std::string(value);
        auto* longer = curl_slist_append(lines.get(), line.c_str());
        if (!longer)
            throw std::bad_alloc();
        (void)lines.release();
        lines.reset(longer);
    };
    for (const auto& [name, value] : request.headers)
        add(name, value);
    add("If-None-Match", request.known.etag);
    add("If-Modified-Since", request.known.last_modified);
    if (lines)
        set(CURLOPT_HTTPHEADER, lines.get());

    const auto code = curl_easy_perform(curl.get());
    if (transfer.thrown)
        std::rethrow_exception(transfer.thrown);
    if (code != CURLE_OK)
        throw HttpFetchError(curl_easy_strerror(code));
    const auto status = status_of(curl.get());
    const bool asked = request.known != HttpValidators{};
    if (status == 304 && asked)
        return {false, request.known};
    if (status != 200)
        throw HttpFetchError("the server answered " + std::to_string(status));
    return {true, std::move(transfer.validators)};
}

struct GunzipStream::Unpack {
    z_stream stream{};
    bool whole{}; // at the end of a member

    Unpack() {
        if (inflateInit2(&stream, 15 + 16) != Z_OK)
            throw HttpFetchError("there is no memory to unpack it");
    }
    ~Unpack() {
        inflateEnd(&stream);
    }
    Unpack(const Unpack&) = delete;
    Unpack& operator=(const Unpack&) = delete;
};

GunzipStream::GunzipStream(uint64_t max_bytes, HttpFetcher::Body out)
    : left_(max_bytes), out_(std::move(out)) {}

GunzipStream::~GunzipStream() = default;

void GunzipStream::pass(std::string_view bytes) {
    if (bytes.size() > left_)
        throw HttpFetchError("the document is too large");
    left_ -= bytes.size();
    if (!bytes.empty())
        out_(bytes);
}

void GunzipStream::unpack(std::string_view bytes) {
    std::array<char, 65536> out;
    while (!bytes.empty()) {
        if (unpack_->whole) {
            // Another member may follow; anything else after the last is padding.
            if (bytes.front() != gzip_magic.front())
                return;
            inflateReset(&unpack_->stream);
            unpack_->whole = false;
        }
        const auto piece = bytes.substr(0, size_t{1} << 20);
        auto& stream = unpack_->stream;
        stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(piece.data()));
        stream.avail_in = static_cast<uInt>(piece.size());
        int code = Z_OK;
        do {
            stream.next_out = reinterpret_cast<Bytef*>(out.data());
            stream.avail_out = static_cast<uInt>(out.size());
            code = inflate(&stream, Z_NO_FLUSH);
            if (code != Z_OK && code != Z_STREAM_END && code != Z_BUF_ERROR)
                throw HttpFetchError("it is a broken gzip file");
            pass({out.data(), out.size() - stream.avail_out});
        } while (code != Z_STREAM_END && stream.avail_out == 0);
        bytes.remove_prefix(piece.size() - stream.avail_in);
        unpack_->whole = code == Z_STREAM_END;
    }
}

void GunzipStream::feed(std::string_view bytes) {
    if (!told_) {
        const auto taken = std::min(bytes.size(), gzip_magic.size() - head_.size());
        head_ += bytes.substr(0, taken);
        bytes.remove_prefix(taken);
        if (head_.size() < gzip_magic.size())
            return;
        told_ = true;
        if (head_ == gzip_magic)
            unpack_ = std::make_unique<Unpack>();
        unpack_ ? unpack(head_) : pass(head_);
    }
    unpack_ ? unpack(bytes) : pass(bytes);
}

void GunzipStream::finish() {
    if (!told_)
        pass(head_);
    if (unpack_ && !unpack_->whole)
        throw HttpFetchError("it is a gzip file cut short");
}

} // namespace macha
