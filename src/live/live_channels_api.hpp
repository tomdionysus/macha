// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "catalogue/catalogue_order.hpp"
#include "contract/thread_safety.hpp"
#include "contract/time_source.hpp"
#include "http/http.hpp"
#include "json.hpp"
#include "live/live_channel_order.hpp"
#include "live/live_channels.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace macha {

// What the live sources of this node offer: /api/v1/live/channels, /groups,
// /guide and /changes. Thread-safe, and only ever reads.
class LiveChannelsApi {
  public:
    // Wall time, since a guide is written in it.
    using UnixMs = std::function<int64_t()>;

    // `channels` is null on a node with no live source; it, `collator` and
    // `time`, which times waits, outlive this. `epoch` is this run's own, so
    // that a revision from before a restart is known for one.
    LiveChannelsApi(const LiveChannels* channels, const TitleCollator& collator, UnixMs now,
                    const TimeSource& time, std::string node_id, std::string epoch);

    static bool routes(std::string_view path);
    HttpResponse handle(const HttpRequest& request);

  private:
    HttpResponse list(const HttpRequest& request);
    HttpResponse groups(const HttpRequest& request);
    HttpResponse guides(const HttpRequest& request);
    HttpResponse one(const HttpRequest& request, std::string_view rest);
    HttpResponse changes(const HttpRequest& request);

    // The order of the channels as they now are, built when they have changed.
    std::shared_ptr<const LiveChannelOrder> order();
    std::string revision_text(uint64_t revision) const;
    // Unset when this run gave no such revision.
    std::optional<uint64_t> own_revision(std::string_view text) const;
    Json channel_json(const LiveChannelEntry& entry, int64_t now) const;
    Json guide_json(const std::string& id, int64_t from, int64_t until) const;

    const LiveChannels* const channels_;
    const TitleCollator& collator_;
    const UnixMs now_;
    const TimeSource& time_;
    const std::string node_id_;
    const std::string epoch_;

    Mutex mutex_;
    std::shared_ptr<const LiveChannelOrder> order_ MACHA_GUARDED_BY(mutex_);
};

} // namespace macha
