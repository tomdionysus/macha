// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace macha {

// What a server gave with a document, sent back to ask whether it has changed.
struct HttpValidators {
    std::string etag;
    std::string last_modified;
    bool operator==(const HttpValidators&) const = default;
};

struct HttpFetchRequest {
    std::string url;
    std::map<std::string, std::string> headers;
    HttpValidators known; // of the copy already held, if any
    uint64_t max_bytes{};
};

struct HttpFetchResult {
    bool changed{}; // false when the server says the known copy still holds
    HttpValidators validators;
};

// Its words never hold the address, which may hold a password.
class HttpFetchError : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

class HttpFetcher {
  public:
    using Body = std::function<void(std::string_view)>;

    virtual ~HttpFetcher() = default;
    // Gives the document to `body` in pieces as it comes. Throws HttpFetchError
    // for any answer but a whole document or "not modified", and whatever `body`
    // throws.
    virtual HttpFetchResult fetch(const HttpFetchRequest& request, const Body& body) = 0;
};

class CurlHttpFetcher final : public HttpFetcher {
  public:
    CurlHttpFetcher();
    ~CurlHttpFetcher() override;
    CurlHttpFetcher(const CurlHttpFetcher&) = delete;
    CurlHttpFetcher& operator=(const CurlHttpFetcher&) = delete;
    HttpFetchResult fetch(const HttpFetchRequest& request, const Body& body) override;
};

// Passes a document on, unpacked when its first bytes say it is a gzip file,
// whatever its name or type says.
class GunzipStream {
  public:
    // Unpacks no more than `max_bytes`.
    GunzipStream(uint64_t max_bytes, HttpFetcher::Body out);
    ~GunzipStream();
    GunzipStream(const GunzipStream&) = delete;
    GunzipStream& operator=(const GunzipStream&) = delete;

    void feed(std::string_view bytes); // throws HttpFetchError
    void finish();                     // throws HttpFetchError for a file cut short

  private:
    struct Unpack;
    void pass(std::string_view bytes);
    void unpack(std::string_view bytes);

    uint64_t left_;
    HttpFetcher::Body out_;
    std::string head_; // until there are bytes enough to tell
    bool told_{};
    std::unique_ptr<Unpack> unpack_;
};

} // namespace macha
