// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "acquisition/cluster_jobs.hpp"
#include "acquisition/ingest.hpp"
#include "http/http.hpp"
#include "subsystem/subsystem_registry.hpp"
#include "torrent/torrent.hpp"
#include "torrent/torrent_coordinator.hpp"

namespace macha {

// HTTP surface for host-filesystem ingest and acquisition producers. Exposes
// Macha-owned typed state only; torrent provider HTML, download links and
// credentials never cross the API boundary.
//
// The download engine is reached through the registry: the libmacha-torrent
// plugin provides it, may be absent here, and is replaced in place on restart.
// Job lists and lookups answer from `jobs` (live local state plus each peer's
// last report) and never survey peers while the client waits. Every route
// works on every node, with or without the torrent plugin.
class AcquisitionApi {
    IngestManager& ingest_;
    SubsystemRegistry& subsystems_;
    TorrentSearchManager& search_;
    ClusterJobView& jobs_;
    TorrentCoordinator& torrents_;

    std::map<NodeId, uint64_t> live_ages() const;
    // The failed files a torrent clear would delete the payload of, from its
    // linked import as the owner shows it. Empty when there are none, or when
    // the owner cannot say (it then keeps the payload).
    std::vector<IngestFailedFile> linked_failed_files(std::string_view torrent_id);
    Json request_json(const TorrentRequest&, const std::map<NodeId, uint64_t>& live_ages) const;

  public:
    AcquisitionApi(IngestManager& ingest, SubsystemRegistry& subsystems,
                   TorrentSearchManager& search, ClusterJobView& jobs, TorrentCoordinator& torrents)
        : ingest_(ingest), subsystems_(subsystems), search_(search), jobs_(jobs),
          torrents_(torrents) {}

    HttpResponse handle(const HttpRequest&);
};

} // namespace macha
