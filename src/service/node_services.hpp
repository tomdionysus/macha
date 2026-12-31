// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "acquisition/ingest.hpp"
#include "api/acquisition_api.hpp"
#include "api/catalogue_api.hpp"
#include "api/manage_api.hpp"
#include "catalogue/catalogue.hpp"
#include "catalogue/catalogue_hints.hpp"
#include "catalogue/catalogue_installer.hpp"
#include "catalogue/catalogue_order.hpp"
#include "metadata/metadata_server.hpp"
#if MACHA_HAVE_BOOKS
#include "catalogue/book_conversion.hpp"
#endif
#include "api/files_api.hpp"
#include "catalogue/cluster_unmatched.hpp"
#include "catalogue/media_catalogue.hpp"
#include "catalogue/media_information.hpp"
#include "cluster/node_resources.hpp"
#include "dagda/context.h"
#include "filesystem/filesystem.hpp"
#include "filesystem/hydration.hpp"
#include "ledger/macha_reachability.hpp"
#include "live/live_api.hpp"
#include "live/live_channels_api.hpp"
#include "live/live_ingest.hpp"
#include "live/live_inputs.hpp"
#include "live/socket_plugin_process.hpp"
#include "log.hpp"
#include "metadata/metadata_manager.hpp"
#include "playback/playback.hpp"
#include "service/availability_service.hpp"
#include "service/maintenance.hpp"
#include "service/maintenance_clock.hpp"
#include "subsystem/subsystem_registry.hpp"
#include "subsystem/subsystem_supervisor.hpp"
#include "torrent/torrent.hpp"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// The node's services, built once local state has recovered: the composition
// root. Members are declared in dependency order (each takes references to
// members declared before it), so construction follows the graph and
// destruction reverses it. start() runs in that order; stop() reverses it,
// pinning the one ordering the graph leaves free (see stop()).
//
// The graph, provider -> dependants:
//   node, resources, routes, registry, port (outside, outlive this)
//   routes         <- ingest, torrent coordinator (their job messages, bound
//                     here once built, unbound before they are destroyed)
//   resources      -> store (activity, DATA, memory, events), filesystem (memory),
//                     playback (rate book, memory), subsystems (DATA, memory)
//   playback       -> filesystem, hydration
//   store          -> metadata, catalogue, filesystem, hydration, builder, maintenance
//   metadata       -> catalogue, filesystem, torrent coordinator, manage API, maintenance
//   catalogue      -> media info, scanner, hydration, catalogue API, manage API, playback,
//                     builder, maintenance; metadata's publication guard calls back
//                     into it (wired at construction, used only after)
//   filesystem     -> media info, scanner, hydration, ingest, catalogue API, manage API,
//                     playback, subsystems, builder
//   hints          -> scanner, ingest, catalogue API, manage API
//   media engine   -> media info, scanner, playback
//   media info     -> scanner, ingest, catalogue API, playback, maintenance
//   scanner        -> catalogue API, manage API, playback
//   hydration      -> subsystems
//   ingest         -> cluster jobs, acquisition API, subsystems
//   torrent search -> acquisition API
//   cluster jobs   -> torrent coordinator, acquisition API
//   torrent coord  -> acquisition API
//   subsystems     (plugins: torrent, FUSE) need ingest, filesystem, hydration
//   resources, live ingest (outside) -> live inputs
//   ledger, builder -> maintenance
namespace macha {

using LifecycleHook = std::function<void(std::string_view event)>;

// What the root is given besides its collaborators: the instruments a test
// injects (production passes none) and when the Service was constructed.
struct NodeServicesInstruments {
    std::shared_ptr<MaintenanceClock> clock;
    MaintenanceTraceHook trace;
    std::function<void(std::string_view)> maintenance_stage_hook;
    LifecycleHook lifecycle;
    Clock::time_point constructed;
};

class NodeServices {
  public:
    // `store`: the opened store node; its owner surface (the census's counts,
    // the reachability provider, the maintenance steps) is the root's, and
    // every other call goes through its Context.
    // `live_ingest`: reads the streams of live channels. Throws
    // std::invalid_argument when it is null and a live source is enabled.
    NodeServices(NodeRuntime&, NodeResources&, LocalState&, dagda::Node& store, MetadataServer&,
                 MessageRoutes&, SubsystemRegistry&, MaintenancePort&, NodeServicesInstruments,
                 LiveIngest* live_ingest);
    ~NodeServices();
    NodeServices(const NodeServices&) = delete;
    NodeServices& operator=(const NodeServices&) = delete;

    // Starts every service, providers before dependants.
    void start();
    // Asks every service to stop and returns: filesystem I/O is cancelled,
    // then each service is asked in reverse order.
    void request_stop();
    // Stops every service (requesting first), dependants before providers.
    void stop();
    // The live-reloadable limits of the services that have any.
    void reconfigure(const Config&);
    // What an observation window samples of the services: each class's idle
    // time, repair's figures (cumulative since start, as Status reports them;
    // a window's rate is the difference between consecutive windows) and,
    // while a mount is published, the frontend's.
    std::map<std::string, uint64_t> observation_gauges();

    MetadataManager& metadata() {
        return metadata_;
    }
    CatalogueManager& catalogue() {
        return catalogue_;
    }
    AvailabilityService& availability() {
        return availability_;
    }
    FilesApi& files_api() {
        return files_api_;
    }
    FileSystem& filesystem() {
        return filesystem_;
    }
    CatalogueHintQueue& catalogue_hints() {
        return catalogue_hints_;
    }
    HydrationManager& hydration() {
        return hydration_;
    }
    IngestManager& ingest() {
        return ingest_;
    }
    ClusterJobView& cluster_jobs() {
        return cluster_jobs_;
    }
    ClusterUnmatchedView& cluster_unmatched() {
        return cluster_unmatched_;
    }
    TorrentCoordinator& torrent_coordinator() {
        return torrent_coordinator_;
    }
    AcquisitionApi& acquisition_api() {
        return acquisition_api_;
    }
    CatalogueApi& catalogue_api() {
        return catalogue_api_;
    }
    ManageApi& manage_api() {
        return manage_api_;
    }
    CatalogueScanner& scanner() {
        return scanner_;
    }
    PlaybackManager& streaming() {
        return streaming_;
    }
    // Null when no live source is enabled.
    LiveInputs* live_inputs() {
        return live_inputs_.get();
    }
    // Answers that live is off when no source is enabled.
    LiveApi& live_api() {
        return live_api_;
    }
    // As live_api() does.
    LiveChannelsApi& live_channels_api() {
        return live_channels_api_;
    }
    SubsystemSupervisor& subsystems() {
        return subsystems_;
    }

  private:
    void note(std::string_view event) const {
        if (instruments_.lifecycle)
            instruments_.lifecycle(event);
    }
    // The claims barrier run before every metadata commit is published.
    MetadataPublicationClaims retain_metadata_publication(const MetadataPublicationContext&);
    void retain_on_peers(const NodeId& origin, uint64_t sequence, const MetadataPublicationClaims&);

    NodeRuntime& node_;
    NodeResources& resources_;
    LocalState& local_;
    dagda::Node& store_node_;
    // The store, through the contract Macha's code calls.
    dagda::Context& context_;
    MetadataServer& metadata_server_;
    MessageRoutes& routes_;
    SubsystemRegistry& registry_;
    MaintenancePort& port_;
    NodeServicesInstruments instruments_;
    bool started_{};
    bool stopped_{};

    PlaybackTracker playback_;
    MetadataManager metadata_;
    AvailabilityService availability_;
    CatalogueManager catalogue_;
    TitleCollator title_collator_;
    CatalogueOrders catalogue_orders_;
    CatalogueInstaller catalogue_installer_;
    FileSystem filesystem_;
    CatalogueHintQueue catalogue_hints_;
    std::shared_ptr<MediaEngine> media_engine_;
    MediaInformationService media_information_;
    CatalogueScanner scanner_;
    HydrationManager hydration_;
    IngestManager ingest_;
    TorrentSearchManager torrent_search_;
    ClusterJobView cluster_jobs_;
    ClusterUnmatchedView cluster_unmatched_;
    TorrentCoordinator torrent_coordinator_;
    AcquisitionApi acquisition_api_;
#if MACHA_HAVE_BOOKS
    // Present when books.conversion is enabled.
    std::unique_ptr<BookConversions> book_conversions_;
#endif
    CatalogueApi catalogue_api_;
    ManageApi manage_api_;
    PlaybackManager streaming_;
    ProcessLogger live_logger_;
    std::vector<std::unique_ptr<SocketPluginProcess>> live_processes_;
    // Present when a live source is enabled.
    std::unique_ptr<LiveInputs> live_inputs_;
    LiveApi live_api_;
    LiveChannelsApi live_channels_api_;
    SubsystemSupervisor subsystems_;
    // What Macha's state refers to, for the store node's collector:
    // registered for Macha's domain while this runs, when it reclaims.
    MachaReachability reachability_;
    bool reachability_registered_{};
    FilesApi files_api_;
    Maintenance maintenance_;
};

} // namespace macha
