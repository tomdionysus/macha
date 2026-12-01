// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "catalogue/catalogue.hpp"
#include "catalogue/catalogue_hints.hpp"
#include "config.hpp"
#include "contract/thread_safety.hpp"
#include "filesystem/filesystem.hpp"
#include "json.hpp"
#include "metadata/metadata_server.hpp"
#include "metadata/namespace_tree.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace macha {

class MediaInformationService;

enum class MediaProbeKind { movie, episode, track, book };

enum class MediaProbeLookupStrategy { automatic, music_release_first, music_recording_first };

// A book's place in one series, as a file or a path names it.
struct MediaProbeSeries {
    std::string name;
    std::optional<double> index;
    auto operator<=>(const MediaProbeSeries&) const = default;
};

struct MediaProbe {
    MediaProbeKind kind{MediaProbeKind::movie};
    std::string path;
    std::string media_id;
    std::string title;
    std::optional<int32_t> year;
    std::optional<std::string> edition;
    std::string series;
    std::optional<int32_t> season;
    std::optional<int32_t> episode;
    std::optional<int32_t> episode_end;
    std::string artist;
    std::string album;
    std::optional<int32_t> disc;
    std::optional<int32_t> track;
    std::optional<std::string> musicbrainz_recording_id;
    std::optional<std::string> musicbrainz_release_id;
    std::optional<std::string> musicbrainz_artist_id;
    // A TMDB movie or TV id: the lookup fetches that record instead of
    // searching by title.
    std::optional<std::string> tmdb_id;
    std::string track_artist;
    std::string album_artist;
    // A book's: its authors in credited order, its series, and what its
    // file says about itself.
    std::vector<std::string> authors;
    std::vector<MediaProbeSeries> book_series;
    std::optional<std::string> isbn;
    std::optional<std::string> language;
    std::optional<std::string> publisher;
    std::optional<std::string> published;
    std::string description;
    std::optional<std::string> openlibrary_edition_id;
    std::optional<std::string> openlibrary_work_id;
    MediaProbeLookupStrategy lookup_strategy{MediaProbeLookupStrategy::automatic};
};

struct MediaProbeContext {
    std::string_view root;
    std::string_view path;
    const FsEntry& entry;
    const MediaProbe* embedded_metadata{};
};

struct MediaProbeCandidate {
    MediaProbe probe;
    int score{};
    std::string generator;
    std::vector<std::string> evidence;
};

struct LocalArtworkCandidate {
    std::string role;
    std::string mime_type;
    Bytes bytes;
};

struct MediaProbeFile {
    std::vector<MediaProbeCandidate> candidates;
    std::vector<LocalArtworkCandidate> artwork;
};

class MediaProbeCandidateGenerator {
  public:
    virtual ~MediaProbeCandidateGenerator() = default;
    virtual std::string_view name() const noexcept = 0;
    virtual std::vector<MediaProbeCandidate> generate(const MediaProbeContext&) const = 0;
};

std::vector<MediaProbeCandidate> probe_media_candidates(const MediaProbeContext&);
std::vector<MediaProbeCandidate> probe_media_candidates(std::string_view path, const FsEntry&,
                                                        std::string_view root = {});
// The same candidate generators over a host file not yet in the namespace;
// audio tags are read with libav when available.
std::vector<MediaProbeCandidate> probe_host_media_candidates(const std::filesystem::path&,
                                                             uint64_t size);
std::optional<MediaProbe> probe_media_path(std::string_view path, const FsEntry&);
// A release's primary artist and its title as MusicBrainz names them, from what
// tags and folders carry ("Artist featuring Guest", "Some Album CDM").
std::string primary_artist_credit(const std::string& credit);
std::string music_album_without_decorations(const std::string& album);
// The folders an import files a track under when its tags name no artist or no
// album. Read back, they name nothing: such a track is matched by its recording.
inline constexpr std::string_view unknown_artist_folder = "Unknown Artist";
inline constexpr std::string_view unknown_album_folder = "Unknown Album";
// A folder of extras, by the names libraries and releases give them: what is in
// one is neither an episode nor a film of its own.
bool media_extras_folder(std::string_view name);
FrameType catalogue_media_profile_frame_type() noexcept;

struct RemoteArtwork {
    std::string item_id;
    std::string role;
    std::string url;
};

struct ProviderMatch {
    std::vector<CatalogueItem> items;
    std::vector<RemoteArtwork> artwork;
};

struct RemoteHttpResponse {
    long status{};
    std::string content_type;
    Bytes body;
    // Retry-After, when given in seconds.
    std::optional<std::chrono::milliseconds> retry_after;
};

class HttpClient {
  public:
    virtual ~HttpClient() = default;
    virtual void request_stop() noexcept {}
    virtual void reset_stop() noexcept {}
    virtual bool stop_requested() const noexcept {
        return false;
    }
    virtual RemoteHttpResponse get(std::string_view url,
                                   const std::vector<std::string>& headers = {},
                                   size_t maximum_bytes = size_t{16} * 1024 * 1024) = 0;
};

class CurlHttpClient final : public HttpClient {
    std::atomic_bool stop_requested_{};

  public:
    CurlHttpClient();
    ~CurlHttpClient() override;
    void request_stop() noexcept override {
        stop_requested_.store(true, std::memory_order_relaxed);
    }
    void reset_stop() noexcept override {
        stop_requested_.store(false, std::memory_order_relaxed);
    }
    bool stop_requested() const noexcept override {
        return stop_requested_.load(std::memory_order_relaxed);
    }
    RemoteHttpResponse get(std::string_view, const std::vector<std::string>&, size_t) override;
};

// A metadata editor request the providers could not satisfy; `status` and
// `code` are the API's answer.
struct ProviderRequestError : std::runtime_error {
    int status;
    std::string code;
    // When a provider said, or this node knows, how long until it can answer.
    std::optional<std::chrono::milliseconds> retry_after;
    ProviderRequestError(int http_status, std::string error_code, const std::string& message,
                         std::optional<std::chrono::milliseconds> retry = {})
        : std::runtime_error(message), status(http_status), code(std::move(error_code)),
          retry_after(retry) {}
};

// A provider that could not answer, as the client is told: the code,
// "Provider unavailable" and, when known, how long until it may. The reason is
// logged here, not sent.
ProviderRequestError provider_unavailable(std::string_view provider, std::string_view reason);
ProviderRequestError provider_unavailable(std::string_view provider, const std::exception& error);

// A provider that allows one request a second per client (MusicBrainz, Open
// Library): every provider instance of that service on a node shares one gate
// and its backoff. After a failure or a rate-limit answer the gate backs off
// for the Retry-After the service gives, else for `backoff_first`, doubling
// to `backoff_max`; a success resets it.
struct ProviderGate {
    // The least time between two requests.
    const std::chrono::steady_clock::duration interval;
    static constexpr std::chrono::seconds backoff_first{2};
    static constexpr std::chrono::seconds backoff_max{60};
    explicit ProviderGate(std::chrono::steady_clock::duration interval = std::chrono::seconds(1))
        : interval(interval) {}
    // Held across the pacing sleep and the HTTP request.
    IoMutex mutex;
    std::chrono::steady_clock::time_point last_request MACHA_GUARDED_BY(mutex){};
    std::chrono::steady_clock::time_point unavailable_until MACHA_GUARDED_BY(mutex){};
    std::chrono::steady_clock::duration backoff MACHA_GUARDED_BY(mutex){};
};

// The numbers a provider reference needs to name one playable item: a TV
// show's season and episode, a release's disc and track.
struct ProviderRefNumbers {
    std::optional<int32_t> season;
    std::optional<int32_t> episode;
    std::optional<int32_t> disc;
    std::optional<int32_t> track;
};

// One image a provider offers for an artwork role.
struct ArtworkOption {
    std::string option_id;
    std::string role;
    std::optional<int32_t> width;
    std::optional<int32_t> height;
    std::string language;
    std::string preview_url; // the provider's own small image, for the client
    std::string url;         // full size; the server fetches it, never the client
};

// A metadata editor's search of one provider.
struct ProviderSearchQuery {
    std::string kind; // movie, show, album, book
    std::string text;
    std::optional<int32_t> year;
    std::string artist; // albums: narrows to releases credited to this artist; books: the author
    size_t limit{10};
};

// One record a provider search found.
struct ProviderSearchResult {
    std::string ref; // what a match by reference takes
    std::string provider;
    std::string kind;
    std::string title;
    std::optional<int32_t> year;
    std::string overview;
    std::string artist;       // albums; books: the first author
    std::string catalogue_id; // the id a match gives the item
};

// One track of a provider's release. A number or length the provider does not
// give is absent.
struct ProviderReleaseTrack {
    std::optional<int32_t> disc_number;  // the medium's position
    std::optional<int32_t> track_number; // the track's position on its medium
    std::string title;                   // the track's title on this release
    std::optional<int64_t> length_ms;
    std::string recording_id;
};

class MetadataProvider {
  public:
    virtual ~MetadataProvider() = default;
    virtual std::string_view name() const noexcept = 0;
    virtual bool supports(MediaProbeKind) const = 0;
    virtual std::optional<ProviderMatch> lookup(const MediaProbe&) = 0;
    virtual std::vector<ProviderSearchResult> search(const ProviderSearchQuery&) {
        return {};
    }
    // Images for a role of record `kind`:`id` (TMDB `movie`/`tv`, MusicBrainz
    // `release`); `numbers` narrow a show to a season or episode.
    virtual std::vector<ArtworkOption> artwork_options(std::string_view /*kind*/,
                                                       std::string_view /*id*/,
                                                       std::string_view /*role*/,
                                                       const ProviderRefNumbers& /*numbers*/) {
        return {};
    }
    // The tracks of release `id`, in the release's own order.
    virtual std::vector<ProviderReleaseTrack> release_tracks(std::string_view /*id*/) {
        return {};
    }
};

class TmdbProvider final : public MetadataProvider {
    HttpClient& http_;
    CatalogueTmdbConfig config_;
    std::string token_;
    std::map<std::string, std::optional<Json>> movie_cache_;
    std::map<std::string, std::optional<Json>> show_cache_;
    std::map<std::string, std::optional<Json>> season_cache_;
    size_t cache_bytes_{};

    Json api(std::string_view path,
             const std::vector<std::pair<std::string, std::string>>& query = {});
    std::optional<Json>
    api_optional(std::string_view path,
                 const std::vector<std::pair<std::string, std::string>>& query = {});
    std::string image_url(std::string_view path) const;
    std::optional<Json> find_show(const MediaProbe&);

  public:
    TmdbProvider(HttpClient&, CatalogueTmdbConfig);
    std::string_view name() const noexcept override {
        return "tmdb";
    }
    bool supports(MediaProbeKind) const override;
    std::optional<ProviderMatch> lookup(const MediaProbe&) override;
    std::vector<ProviderSearchResult> search(const ProviderSearchQuery&) override;
    std::vector<ArtworkOption> artwork_options(std::string_view kind, std::string_view id,
                                               std::string_view role,
                                               const ProviderRefNumbers& numbers) override;
    size_t cache_entries() const noexcept {
        return movie_cache_.size() + show_cache_.size() + season_cache_.size();
    }
    size_t cache_bytes() const noexcept {
        return cache_bytes_;
    }
};

class MusicBrainzProvider final : public MetadataProvider {
    HttpClient& http_;
    CatalogueMusicBrainzConfig config_;
    std::map<std::string, std::optional<Json>> release_cache_;
    std::map<std::string, std::optional<Json>> release_id_cache_;
    std::map<std::string, std::optional<Json>> recording_cache_;
    // A release's Cover Art Archive listing; empty for a release with no art.
    std::map<std::string, std::optional<Json>> cover_art_cache_;
    size_t cache_bytes_{};
    std::shared_ptr<ProviderGate> gate_;
    bool interactive_{};

    Json api(std::string_view path,
             const std::vector<std::pair<std::string, std::string>>& query = {});
    std::optional<Json> release_by_id(std::string_view);
    std::optional<Json> find_release(const MediaProbe&);
    std::optional<Json> find_recording(const MediaProbe&);
    // The listing artwork_options() offers and cover_url() chooses from, one
    // fetch for both. Throws when the archive answers neither 200 nor 404.
    std::optional<Json> cover_art(std::string_view release_id);
    std::optional<std::string> cover_url(std::string_view release_id);

  public:
    // An interactive provider (the editor's) waits out a backoff of up to
    // `interactive_wait_max` and tries a failed request once more; a
    // background one is refused at once.
    static constexpr std::chrono::seconds interactive_wait_max{5};
    MusicBrainzProvider(HttpClient&, CatalogueMusicBrainzConfig,
                        std::shared_ptr<ProviderGate> gate = {}, bool interactive = false);
    std::string_view name() const noexcept override {
        return "musicbrainz";
    }
    bool supports(MediaProbeKind) const override;
    std::optional<ProviderMatch> lookup(const MediaProbe&) override;
    std::vector<ProviderSearchResult> search(const ProviderSearchQuery&) override;
    std::vector<ArtworkOption> artwork_options(std::string_view kind, std::string_view id,
                                               std::string_view role,
                                               const ProviderRefNumbers& numbers) override;
    std::vector<ProviderReleaseTrack> release_tracks(std::string_view id) override;
    size_t cache_entries() const noexcept {
        return release_cache_.size() + release_id_cache_.size() + recording_cache_.size() +
               cover_art_cache_.size();
    }
    size_t cache_bytes() const noexcept {
        return cache_bytes_;
    }
};

class DiscogsProvider final : public MetadataProvider {
    HttpClient& http_;
    CatalogueDiscogsConfig config_;
    std::string token_;
    std::map<std::string, std::optional<Json>> search_cache_;
    std::map<std::string, std::optional<Json>> release_cache_;
    size_t cache_bytes_{};
    std::chrono::steady_clock::time_point last_request_{};
    std::chrono::steady_clock::time_point unavailable_until_{};

    Json api(std::string_view path,
             const std::vector<std::pair<std::string, std::string>>& query = {});
    std::optional<Json> release_by_id(std::string_view);
    std::optional<Json> find_release(const MediaProbe&);

  public:
    DiscogsProvider(HttpClient&, CatalogueDiscogsConfig);
    std::string_view name() const noexcept override {
        return "discogs";
    }
    bool supports(MediaProbeKind) const override;
    std::optional<ProviderMatch> lookup(const MediaProbe&) override;
    size_t cache_entries() const noexcept {
        return search_cache_.size() + release_cache_.size();
    }
    size_t cache_bytes() const noexcept {
        return cache_bytes_;
    }
};

// The version of the rules the scanner catalogues a book by, stamped on each
// book as external_ids.macha_book_rules: a scanner book stamped otherwise (or
// not at all) is read again from its file and replaced.
inline constexpr std::string_view catalogue_book_rules = "3";

#if MACHA_HAVE_BOOKS
// The names a book's author credit lists, given name first, placeholders dropped.
std::vector<std::string> split_authors(std::string_view value);
// A file's title without a store's series clutter, and the series it names.
std::pair<std::string, std::vector<MediaProbeSeries>> book_title_series(std::string title);
// A publication date as YYYY-MM-DD when it is a timestamp; otherwise as given.
std::string book_date(std::string value);
// An Open Library series entry that says it is a series.
std::optional<MediaProbeSeries> openlibrary_series(std::string_view value);
#endif

#if MACHA_HAVE_BOOKS
// Open Library, for books: no key, one request a second, covers by cover id.
class OpenLibraryProvider final : public MetadataProvider {
    HttpClient& http_;
    CatalogueOpenLibraryConfig config_;
    std::map<std::string, std::optional<Json>> edition_cache_;
    std::map<std::string, std::optional<Json>> work_cache_;
    std::map<std::string, std::optional<Json>> author_cache_;
    std::map<std::string, std::optional<Json>> search_cache_;
    size_t cache_bytes_{};
    std::shared_ptr<ProviderGate> gate_;
    bool interactive_{};

    Json api(std::string_view path,
             const std::vector<std::pair<std::string, std::string>>& query = {});
    // None for a record Open Library has not got.
    std::optional<Json>
    api_optional(std::string_view path,
                 const std::vector<std::pair<std::string, std::string>>& query = {});
    std::optional<Json> edition_by_isbn(std::string_view isbn);
    std::optional<Json> edition_by_id(std::string_view olid);
    std::optional<Json> work_by_id(std::string_view olid);
    std::optional<Json> author_by_id(std::string_view olid);
    std::optional<Json> search_books(const MediaProbe&);
    std::string cover_url(std::string_view cover_id) const;

  public:
    static constexpr std::chrono::seconds interactive_wait_max{5};
    OpenLibraryProvider(HttpClient&, CatalogueOpenLibraryConfig,
                        std::shared_ptr<ProviderGate> gate = {}, bool interactive = false);
    std::string_view name() const noexcept override {
        return "openlibrary";
    }
    bool supports(MediaProbeKind) const override;
    std::optional<ProviderMatch> lookup(const MediaProbe&) override;
    std::vector<ProviderSearchResult> search(const ProviderSearchQuery&) override;
    std::vector<ArtworkOption> artwork_options(std::string_view kind, std::string_view id,
                                               std::string_view role,
                                               const ProviderRefNumbers& numbers) override;
    size_t cache_entries() const noexcept {
        return edition_cache_.size() + work_cache_.size() + author_cache_.size() +
               search_cache_.size();
    }
    size_t cache_bytes() const noexcept {
        return cache_bytes_;
    }
};

// The catalogue items a book probe describes on its own: the book, its
// authors and its series, with ids from the ISBN or the normalised names so
// files scanned on any node meet at the same items. The probe must have a
// title and an author.
std::optional<ProviderMatch> book_match_from_probe(const MediaProbe&);

#endif

class CatalogueScanProvider {
  public:
    virtual ~CatalogueScanProvider() = default;
    virtual std::string_view name() const noexcept = 0;
    virtual const std::vector<std::string>& roots() const noexcept = 0;
    // Whether this provider's files have playback profiles to build.
    virtual bool profiles_media() const noexcept {
        return true;
    }
    // Cheap discovery predicate: never reads media; probing is hint processing.
    virtual bool accepts_path(std::string_view path) const noexcept = 0;
    virtual MediaProbeFile probe_file(FileSystem&, std::string_view root, std::string_view path,
                                      const FsEntry&) = 0;
    std::vector<MediaProbeCandidate> probe_candidates(FileSystem& fs, std::string_view root,
                                                      std::string_view path, const FsEntry& entry) {
        return probe_file(fs, root, path, entry).candidates;
    }
    std::optional<MediaProbe> probe(FileSystem& fs, std::string_view root, std::string_view path,
                                    const FsEntry& entry) {
        auto candidates = probe_candidates(fs, root, path, entry);
        if (candidates.empty())
            return {};
        return std::move(candidates.front().probe);
    }
    virtual std::optional<ProviderMatch> lookup(const MediaProbe&) = 0;
    // The named metadata provider ("tmdb", "musicbrainz") when it is configured.
    virtual MetadataProvider* metadata(std::string_view) noexcept {
        return nullptr;
    }
};

class MovieScanProvider final : public CatalogueScanProvider {
    std::vector<std::string> roots_;
    std::unique_ptr<TmdbProvider> metadata_;

  public:
    MovieScanProvider(HttpClient&, CatalogueMovieProviderConfig);
    std::string_view name() const noexcept override {
        return "movies";
    }
    const std::vector<std::string>& roots() const noexcept override {
        return roots_;
    }
    bool accepts_path(std::string_view path) const noexcept override;
    MediaProbeFile probe_file(FileSystem&, std::string_view, std::string_view,
                              const FsEntry&) override;
    std::optional<ProviderMatch> lookup(const MediaProbe& probe) override {
        return metadata_ ? metadata_->lookup(probe) : std::nullopt;
    }
    MetadataProvider* metadata(std::string_view provider) noexcept override {
        return metadata_ && provider == metadata_->name() ? metadata_.get() : nullptr;
    }
};

class TvScanProvider final : public CatalogueScanProvider {
    std::vector<std::string> roots_;
    std::unique_ptr<TmdbProvider> metadata_;

  public:
    TvScanProvider(HttpClient&, CatalogueTvProviderConfig);
    std::string_view name() const noexcept override {
        return "tv";
    }
    const std::vector<std::string>& roots() const noexcept override {
        return roots_;
    }
    bool accepts_path(std::string_view path) const noexcept override;
    MediaProbeFile probe_file(FileSystem&, std::string_view, std::string_view,
                              const FsEntry&) override;
    std::optional<ProviderMatch> lookup(const MediaProbe& probe) override {
        return metadata_ ? metadata_->lookup(probe) : std::nullopt;
    }
    MetadataProvider* metadata(std::string_view provider) noexcept override {
        return metadata_ && provider == metadata_->name() ? metadata_.get() : nullptr;
    }
};

class MusicScanProvider final : public CatalogueScanProvider {
    std::vector<std::string> roots_;
    std::vector<std::unique_ptr<MetadataProvider>> metadata_;
    size_t max_artwork_bytes_{};

  public:
    MusicScanProvider(HttpClient&, CatalogueMusicProviderConfig,
                      size_t max_artwork_bytes = size_t{16} * 1024 * 1024,
                      std::shared_ptr<ProviderGate> musicbrainz_gate = {},
                      bool interactive = false);
    std::string_view name() const noexcept override {
        return "music";
    }
    const std::vector<std::string>& roots() const noexcept override {
        return roots_;
    }
    bool accepts_path(std::string_view path) const noexcept override;
    MediaProbeFile probe_file(FileSystem&, std::string_view, std::string_view,
                              const FsEntry&) override;
    std::optional<ProviderMatch> lookup(const MediaProbe& probe) override;
    MetadataProvider* metadata(std::string_view provider) noexcept override;
};

#if MACHA_HAVE_BOOKS
// Books under their roots: an EPUB's own metadata first, then the path, then
// Open Library; a book the provider cannot find is catalogued from the file.
class BookScanProvider final : public CatalogueScanProvider {
    std::vector<std::string> roots_;
    std::unique_ptr<OpenLibraryProvider> metadata_;
    size_t max_artwork_bytes_{};

  public:
    BookScanProvider(HttpClient&, CatalogueBookProviderConfig,
                     size_t max_artwork_bytes = size_t{16} * 1024 * 1024,
                     std::shared_ptr<ProviderGate> openlibrary_gate = {}, bool interactive = false);
    std::string_view name() const noexcept override {
        return "books";
    }
    const std::vector<std::string>& roots() const noexcept override {
        return roots_;
    }
    bool profiles_media() const noexcept override {
        return false;
    }
    bool accepts_path(std::string_view path) const noexcept override;
    MediaProbeFile probe_file(FileSystem&, std::string_view, std::string_view,
                              const FsEntry&) override;
    std::optional<ProviderMatch> lookup(const MediaProbe& probe) override;
    MetadataProvider* metadata(std::string_view provider) noexcept override {
        return metadata_ && provider == metadata_->name() ? metadata_.get() : nullptr;
    }
};

#endif

struct ProviderRefMatch {
    std::string leaf_id;
    std::vector<std::string> item_ids;
};

// The files under one catalogue root in one metadata snapshot. Discovery and the
// reconciliation's namespace signature must share a generation: never mix this
// with live readdir()/getattr().
std::vector<std::pair<std::string, FsEntry>>
catalogue_snapshot_files(std::string_view root, const MetadataSnapshot& namespace_snapshot,
                         const NamespaceNodeStore* namespace_nodes, std::stop_token stop = {});

class CatalogueScanner {
    NodeRuntime& node_;
    MetadataServer& metadata_server_;
    FileSystem& fs_;
    CatalogueManager& catalogue_;
    CatalogueHintQueue& hints_;
    // Held across probe_unmatched()'s media probe and the namespace walk of
    // request_media_profiles().
    mutable IoMutex config_mutex_;
    CatalogueScannerConfig config_ MACHA_GUARDED_BY(config_mutex_);
    std::unique_ptr<HttpClient> http_;
    std::unique_ptr<HttpClient> provider_http_;
    std::shared_ptr<MediaEngine> profile_engine_;
    MediaInformationService* media_information_{};
    // Replaced only by reconfigure(), with the worker stopped: the worker
    // reads it under config_mutex_ and uses the providers outside it.
    std::vector<std::unique_ptr<CatalogueScanProvider>> providers_ MACHA_GUARDED_BY(config_mutex_);
    // The metadata editor's own providers, over the unbudgeted client so an
    // operator's request never waits on a scan's budget. Several sets: a
    // provider keeps unsynchronised caches, so a set serves one request at a
    // time and its lock is held across the call out to the provider.
    // Requests take the sets in turn, so one slow answer holds up one set,
    // not the editor.
    struct EditorSeat {
        IoMutex mutex;
        std::vector<std::unique_ptr<CatalogueScanProvider>> providers MACHA_GUARDED_BY(mutex);
    };
    static constexpr size_t editor_seats = 4;
    std::array<EditorSeat, editor_seats> editor_seats_;
    // The options last offered for a reference and role, by when they lapse.
    static constexpr size_t artwork_options_max = 128;
    static constexpr std::chrono::minutes artwork_options_kept{10};
    Mutex artwork_options_mutex_;
    std::map<std::string, std::pair<Clock::time_point, std::vector<ArtworkOption>>>
        artwork_options_ MACHA_GUARDED_BY(artwork_options_mutex_);
    // The artwork each provider image URL was stored as. A URL whose image
    // this node still holds is not fetched again.
    static constexpr size_t remote_artwork_max = 4096;
    Mutex remote_artwork_mutex_;
    std::map<std::string, CatalogueArtwork> remote_artwork_ MACHA_GUARDED_BY(remote_artwork_mutex_);
    // The seat for a record: every call about one record takes the same seat,
    // whose provider has already cached it, and other records spread over the
    // rest.
    EditorSeat& editor_seat(std::string_view record) noexcept {
        return editor_seats_[std::hash<std::string_view>{}(record) % editor_seats];
    }
    std::shared_ptr<ProviderGate> musicbrainz_gate_{std::make_shared<ProviderGate>()};
    std::shared_ptr<ProviderGate> openlibrary_gate_{std::make_shared<ProviderGate>()};
    std::atomic_bool rescan_requested_{};
    // Owned by the instantiator's thread (start/stop/reconfigure).
    std::jthread worker_;
    const std::chrono::milliseconds diagnostic_interval_{std::chrono::seconds(5)};

    void configure_providers() MACHA_REQUIRES(config_mutex_);
    bool coordinator() const;
    void loop(const std::stop_token&);
    size_t scan_once(const std::stop_token&, bool force, std::string_view hint_source,
                     int hint_priority, bool unique_source_ref = false);
    struct PreparedHintMatch {
        std::string hint_id;
        std::string provider;
        std::string media_id;
        std::vector<std::string> catalogue_item_ids;
        std::vector<CatalogueItem> items;
        std::string result;
        unsigned attempts{};
        std::optional<MediaProbeResult> media_profile;
        // Scanner books under older book rules that this match replaces.
        std::vector<std::string> superseded;
    };
    struct HintBatchResult {
        size_t claimed{};
        size_t catalogued{};
    };

    HintBatchResult process_hint_batch(const std::stop_token&, size_t max_hints);
    CatalogueScanProvider* provider_for_path(std::string_view path, std::string& root) const
        MACHA_REQUIRES(config_mutex_);
    // Fetch and stage the provider artwork `match` names onto its items. An
    // item `locked` names keeps its artwork. False when `stop` interrupted it.
    // The staging carries `frame`, the class of whoever asked.
    bool stage_remote_artwork(ProviderMatch& match,
                              const std::function<bool(std::string_view)>& locked,
                              std::stop_token stop, size_t max_artwork_bytes,
                              ArtworkTickets& artwork_batch, FrameType frame);
    // The editor's metadata provider for a scan provider ("movies", "tv",
    // "music") and a metadata provider name.
    static MetadataProvider*
    editor_metadata(const std::vector<std::unique_ptr<CatalogueScanProvider>>& providers,
                    std::string_view scan_provider, std::string_view metadata_provider);

  public:
    // One hint against one namespace snapshot. A hint created after
    // `snapshot_taken_unix_ms` may name a file the snapshot lacks, and is
    // deferred rather than failed.
    std::optional<PreparedHintMatch> prepare_hint(const CatalogueHint&, const std::stop_token&,
                                                  const MetadataSnapshot& namespace_snapshot,
                                                  uint64_t snapshot_taken_unix_ms,
                                                  ArtworkTickets& artwork_batch);

    CatalogueScanner(NodeRuntime&, MetadataServer&, FileSystem&, CatalogueManager&,
                     CatalogueHintQueue&, CatalogueScannerConfig, std::unique_ptr<HttpClient> = {},
                     std::chrono::milliseconds diagnostic_interval = std::chrono::seconds(5),
                     std::shared_ptr<MediaEngine> profile_engine = {},
                     MediaInformationService* media_information = nullptr);
    ~CatalogueScanner();
    void start();
    void request_stop();
    void stop();
    void reconfigure(CatalogueScannerConfig);
    // Whether scanning is configured on.
    bool enabled() const {
        Lock lock(config_mutex_);
        return config_.enabled;
    }
    void request_rescan();
    size_t request_media_profiles(const std::vector<std::string>& media_ids);
    // An unmatched file's candidates; the hint may be this node's or a peer's.
    std::vector<MediaProbeCandidate> probe_unmatched(const CatalogueHint& hint);
    // Match an unmatched file to a provider reference (`tmdb:movie:<id>`,
    // `tmdb:tv:<id>`, `musicbrainz:release:<mbid>`): fetch the record, build
    // the hierarchy, stage its artwork and bind the file, as a scan match
    // would. Its DATA work carries `frame`, the asking request's class.
    // Throws ProviderRequestError with the API's answer.
    ProviderRefMatch match_unmatched_ref(const CatalogueHint& hint, std::string_view ref,
                                         const ProviderRefNumbers& numbers, FrameType frame);
    // Search the provider for a kind (movie, show: TMDB; album: MusicBrainz).
    // A result's catalogue_id is kept only when the catalogue holds that item.
    // Throws ProviderRequestError with the API's answer.
    std::vector<ProviderSearchResult> search_providers(const ProviderSearchQuery&);
    // The images a provider offers for one role of a reference: `poster` or
    // `backdrop` for a movie or show, `poster` for a season (`numbers.season`),
    // `still` for an episode (season and episode), `cover` for a release.
    // Throws ProviderRequestError with the API's answer.
    std::vector<ArtworkOption> artwork_options(std::string_view ref, std::string_view role,
                                               const ProviderRefNumbers& numbers);
    // The tracks of a provider's release (`musicbrainz` and a release MBID),
    // in the release's own order. Throws ProviderRequestError with the API's
    // answer.
    std::vector<ProviderReleaseTrack> release_tracks(std::string_view provider,
                                                     std::string_view release_id);
    // Fetch one listed option and make it the item's artwork for the role.
    // The reference is the item's own unless `ref` names one. Locks the item
    // unless `lock` is false. Its DATA work carries `frame`, the asking
    // request's class. Throws ProviderRequestError.
    CatalogueItem choose_artwork(std::string_view item_id, std::string_view role,
                                 std::string_view option_id, std::optional<std::string> ref,
                                 ProviderRefNumbers numbers, bool lock, FrameType frame);
    size_t scan_once();
};

} // namespace macha
