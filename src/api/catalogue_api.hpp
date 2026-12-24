// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "api/item_availability.hpp"

#include "catalogue/catalogue.hpp"
#include "catalogue/catalogue_hints.hpp"
#include "catalogue/catalogue_order.hpp"
#include "catalogue/conversions.hpp"
#include "http/http.hpp"

#include <chrono>
#include <functional>

namespace macha {

class CatalogueApi {
  public:
    using MediaContent = std::function<std::optional<MediaContentSource>(const std::string&)>;

  private:
    CatalogueManager& catalogue_;
    CatalogueHintQueue& hints_;
    CatalogueOrders& orders_;
    // Draws each multipart/byteranges boundary.
    Entropy entropy_;
    // A media id's file for the content route; absent in fixtures without a
    // filesystem.
    MediaContent media_content_;
    // Book conversions on this node; null when there are none here.
    MediaConversions* conversions_{};
    std::function<size_t(const std::vector<std::string>&)> request_media_profiles_;
    // Resolves a media profile now, at foreground priority, and persists it:
    // clients need the facts, so "no profile yet" is never an answer. Absent only
    // in fixtures without an engine.
    std::function<std::optional<MediaProbeResult>(const std::string&)> resolve_media_profile_;
    std::chrono::milliseconds artwork_capability_ttl_;
    // The size of a media id's file, when this node can find it.
    std::function<std::optional<uint64_t>(const std::string&)> media_size_;
    // A media id's keyframe byte index, stored or built now; empty when this
    // node cannot find the file.
    std::function<std::optional<Bytes>(const std::string&)> keyframe_index_;
    // The last availability survey, or null; absent in fixtures without one.
    std::function<std::shared_ptr<const AvailabilitySnapshot>()> availability_;
    ItemAvailabilityCache item_availability_;
    // The per-item table for this catalogue snapshot and the last survey.
    std::shared_ptr<const ItemAvailabilityTable>
    item_availability(const std::shared_ptr<const CatalogueView>&);
    // The installed root and the very view it names; `route` names the work.
    std::pair<std::optional<ObjectId>, std::shared_ptr<const CatalogueView>>
    view_of_head(const char* route);
    HttpResponse list_items(const HttpRequest&);
    // The change feed: the shards' ids, and one shard's items by its id.
    HttpResponse list_shards();
    HttpResponse shard(std::string_view id);
    // Whether the media is a book's file, which has no playback profile.
    bool book_media(const std::string& media_id);
    HttpResponse media_content(const HttpRequest&, const std::string& media_id);
    HttpResponse media_conversion(const HttpRequest&, const std::string& media_id,
                                  std::string_view rest);

  public:
    using AvailabilitySource = std::function<std::shared_ptr<const AvailabilitySnapshot>()>;
    CatalogueApi(CatalogueManager& catalogue, CatalogueHintQueue& hints, CatalogueOrders& orders,
                 Entropy entropy,
                 std::function<size_t(const std::vector<std::string>&)> request_media_profiles = {},
                 std::function<std::optional<MediaProbeResult>(const std::string&)>
                     resolve_media_profile = {},
                 std::chrono::milliseconds artwork_capability_ttl = std::chrono::hours(24 * 30),
                 std::function<std::optional<uint64_t>(const std::string&)> media_size = {},
                 std::function<std::optional<Bytes>(const std::string&)> keyframe_index = {},
                 AvailabilitySource availability = {}, MediaContent media_content = {},
                 MediaConversions* conversions = nullptr)
        : catalogue_(catalogue), hints_(hints), orders_(orders), entropy_(std::move(entropy)),
          media_content_(std::move(media_content)), conversions_(conversions),
          request_media_profiles_(std::move(request_media_profiles)),
          resolve_media_profile_(std::move(resolve_media_profile)),
          artwork_capability_ttl_(artwork_capability_ttl), media_size_(std::move(media_size)),
          keyframe_index_(std::move(keyframe_index)), availability_(std::move(availability)) {}
    HttpResponse handle(const HttpRequest&);
    // Recognises a self-authorising capability URL (an artwork GET with a valid,
    // unexpired signature) so HttpServer exempts it from the bearer-token check.
    // The signature is verified here, so an unsigned request to the same path
    // falls through to the normal check.
    bool capability_request(const HttpRequest&) const;
};

} // namespace macha
