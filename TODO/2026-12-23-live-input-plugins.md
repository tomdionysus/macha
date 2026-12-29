# Live inputs as plugins (plan, 2026-12-23)

The maintainer, 2026-12-23: "Inputs should be plugin based. A plugin may involve a live catalogue/channel source,
including text and graphics." What is built is said below. This replaces the fixed adapters (HLS pull, SRT/RTMP) in the live
streams entry in `ACTIVE.md`: they become the first plugins.

## What a plugin is

A plugin is a source of channels. It gives Macha three things, and Macha does everything after that (ingest,
the rolling buffer, the live playlist, recording, pause, pacing, the API):

- **A channel catalogue:** channels with id, name, number, group, logo, and a guide (programmes with start, end,
  title, description, category, artwork). It can change at any time; the plugin pushes changes, and Macha keeps
  the last good copy when the plugin is down.
- **Text and graphics:** per channel or per programme, timed or standing. Examples: a score line, a tournament
  table, a ticker, a lower third, a logo. Each is data (text with a kind, or an image with its size), never
  burned into the video: the Pi 5 cannot encode, so Macha copies and remuxes only. Clients draw them. A plugin
  can also name a WebVTT or timed-metadata track inside the stream, which Macha passes through.
- **A stream on request:** given a channel id, the plugin answers with a stream Macha's libav pipeline reads: a URL
  (HLS, MPEG-TS over HTTP, SRT, RTMP) or a byte pipe of MPEG-TS. Macha opens it only while someone watches or
  records.

Built-in plugins, first: `hls-url` (an M3U playlist with optional XMLTV guide), `push` (own cameras by SRT/RTMP).

## Where a plugin runs (decided)

Out of process (the maintainer, 2026-12-23, question dialog: "Own process"). Each plugin is its own program, started
and stopped by Macha, speaking a small versioned protocol (JSON lines over a Unix socket, stream bytes on a pipe or as
a URL). A crashing or hanging plugin costs only its own channels; it can be written in any language; it runs in its
own systemd sandbox with no access to the store.

As built (2026-12-24): one Unix socket is the plugin's standard input and output, and the last 400 bytes of its standard
error go to the log when it ends. It gets the environment it is given and no other descriptor of Macha's, in its own process
group at nice 10. Silent for 10 s after its start, a line over 8 MiB, a broken message or input it does not read ends it; it
is started again after a backoff, and one that uses up its budget rests 10 minutes and is tried again, never given up.
An open not answered in 15 s is unavailable.

**The sandbox (built 2026-12-24).** A child of Macha would have its user, its credentials and `CAP_LINUX_IMMUTABLE`, and the live
kernels are built without Landlock, so a plugin runs in a systemd unit of its own, reached by a socket:
- `systemd/macha-live.socket.in` and `macha-live@.service.in` are templates, filled in once for each plugin:
  `/run/macha-live/NAME.sock` starts `macha-live-NAME`. Only Macha's user may connect, and each connection is one plugin.
- The unit has a user of its own, no capability, and an empty root with only programs, libraries and what a network client reads
  bound into it. Its network is open, the LAN included, since a source may be there.
- `SocketPluginProcess` connects; `macha-live-runner`, the unit's main process, gives the plugin the connection and ends when
  either side does. systemd then kills all that is left. The plugin's standard error goes to the journal.
- `tests/live_sandbox_check.sh` proves it in the real units, as root on a build Pi: 10 of 10 on build-2, and 0 of 10 with the
  sandbox taken out ("open"). Not yet run on a live node.
- live-a and live-b have no memory controller, so `MemoryMax` does nothing there; `LimitDATA` bounds each process instead,
  and a plugin of several processes may use more in total.
- The units and the runner are installed with the first plugin: the CMake install and `debian/macha.install`.

## Inside Macha (IoC)

- Port `LiveSource` (catalogue, graphics feed, open stream), one adapter that runs an out-of-process plugin, and a
  fake for tests. The composition root reads the configured plugins and builds one adapter per plugin; nothing
  else names a process or socket.
- The channel session, live playlist and recorder take a `LiveSource&` and know nothing of plugins.
- `LiveWindow` (built 2026-12-24) is the rolling buffer and the playlist: by default 6 s targets, 60 s listed and
  64 MiB. A segment stays for the playlist's length and its own after it leaves the playlist (RFC 8216, 6.2.2).
- `LiveSession` (written 2026-12-24) is one channel being watched: one connection for all its viewers, made again when it is
  lost, and closed when nobody has asked for anything for 30 s. `LiveIngest` is its port to what reads the stream.
- The window's memory (written 2026-12-25): `LiveWindow` charges each segment and init segment to the node's
  `RetainedMemoryLedger` (foreground, `playback_segment`), and the charge goes with the bytes, so one a viewer is still being
  sent stays charged. While the ledger is full the window shortens, to three targets at the least, with one WARN and one line
  when it is back; there it takes the new segment through `restore`, which is never refused.
- **The sessions' owner, `LiveSessions` (written 2026-12-26, not built).** One session for each channel being watched here.
  - `watch(channel id)` gives the channel's session, started if there is none, or says why not: no such channel; refused, with
    the source's reason; or try later. It uses `LiveSession::join()`, so nobody is let into a session that is ending.
  - Try later: the source is down, every worker is busy, or the ledger has no room for the shortest window at the byte limit
    (`max_bytes` x three targets / `listed`, 19 MiB by default). The room is asked for with `try_acquire` and given back at once.
  - A refused session is remembered for 30 s and its reason given again, so a player that keeps asking does not make the node
    ask the source each time.
  - It names no thread. The composition root starts N workers that call `run(stop)`: each takes a waiting session and runs it to
    its end. N is the most channels at once (4 by default), so it bounds connections and memory too.
  - Sources are handed in by name, as `LiveChannels` has them. The window's and the ingest's targets come from one value.
  - The segment being assembled is not charged: at most 64 MiB for each worker, and 6 s of stream in practice.
  - Tests, red first: two viewers share one connection; a new viewer after the end gets a new session; each reason to refuse;
    a refusal is not asked again until its time; stop ends the running ones and those still waiting.
  - Two nodes number a channel's segments differently, so a viewer must stay on one. Film playback does this already: a session
    is pinned to its node and the client addresses that node (`docs/streaming.md`). The API is to give each live viewer such a
    session (below).
  - A source whose `open()` throws is a lost connection, tried again like any other (2026-12-26): let through, it would end the
    worker's thread and leave viewers with a session that says "connecting" for ever. The owner has no catch of its own.
- **The API for watching (design settled 2026-12-26 after reading the film side; written for 0.98.0, not built; sent to Core, the phone client and Tizen 2026-12-26).** It follows film
  playback (`docs/streaming.md`), so a client's player code carries over:
  - `POST /api/v1/live/sessions` with `channel_id` makes one viewer's session, pinned to this node, under the account's bearer token.
    `GET /api/v1/live/sessions` lists the caller's own under `items`, with the `account` block. `GET` and `DELETE
    /api/v1/live/sessions/{id}`; another account's id is 404, as for films. The answer has the state (`connecting`, `live`, `ended`),
    the reason when there is one, and `stream.url`. The role is `media_viewer`, which `Service::required_role` gives these paths already.
  - The stream is `/api/v1/live/sessions/{id}/stream/{capability}/live.m3u8` with its segments beside it: no bearer token, since native
    players send no headers, so `Service::capability_request` must know the path. The capability is compared in constant time. `POST
    .../stream/{capability}/close` closes it from a page going away, as for films.
  - `LiveNotWatched` answers: `unknown` is 404, `refused` is 422 with the source's reason, `later` is 503 with `Retry-After`.
  - What is not there yet is held by the HTTP server's deferral (`HttpDeferral`, `src/http/http.hpp`; no thread), woken by the window's
    `wake`, up to `streaming.segment_timeout_ms`; then `500 segment_not_ready` with `Retry-After: 1`, the film's answer and for its reason.
    A segment that has left the window is 404. When the channel's session has ended the stream answers `410 live_session_ended`, and the
    viewer makes a new one: a new channel session numbers its segments afresh, so the old playlist cannot carry on.
  - **Counted apart from films**, against the same settings (`streaming.max_sessions_per_account`, `streaming.max_sessions`) and with the same
    refusals (`429 account_session_limit`, `resource_limit`). The films' count is inside `PlaybackManager`, under its lock, and guards
    pipelines and transcodes; a live viewer holds one small record, and `live.channels` bounds what costs. So an account may hold the cap of each.
  - A viewer's session goes after 120 s without a request. Old ones are dropped when the next request comes, so there is no thread
    for it. The channel's own session ends 30 s after its last request.
  - One class, `LiveApi`, handed the `LiveSessions`, the entropy, the time source and the limits; `NodeServices` holds it beside
    `LiveInputs`. With no live source on, these paths answer `503 live_disabled`, as `streaming_disabled` does.
  - **Settled with Core, the phone client and Tizen (2026-12-26, from their answers; where it differs from the points above, this holds):**
    - *Container.* The request takes `container`, `fmp4` (the default) or `mpegts`: the television's native player shows HEVC black and AAC
      silent in fMP4. The answer states the container and, once known, each stream's codec, size and whether it is interlaced; the client judges
      whether it can play them, as with films' facts. Streams are copied, never transcoded. The source still has one connection: the ingest
      muxes a second container from the same packets, only once someone asks for it. Today `LibavIngest` writes fMP4 only and `LiveSessions` asks
      for nothing else, so this is new work in the ingest, `LiveSession` and `LiveSessions`, before `LiveApi`.
      How (decided 2026-12-26 after reading the ingest; written, not built; a fifth layer, on top of `inputs-tree`):
      - `LiveIngestSink` gets `wants(container)`, asked as each segment begins; `init` and `segment` name their container; `tracks(...)` gives the
        codec, size and interlacing once per connection; `cannot(container, reason)` says that the picture does not fit that container.
        The connection then stays open while the channel is watched: broadcast's MPEG-2 picture fits MPEG-TS and not fMP4, so a client that
        is refused one asks for the other, and must not need a second connection. Only a picture that fits neither ends the session.
        Of several sounds the one that the most containers carry is taken.
      - `LibavIngest`'s `Connection` keeps one `Output` for each wanted container and cuts them together. A container first wanted in the middle
        starts at the next cut that falls on a keyframe. Each output has its own streams and timestamp repair for a track.
      - The MPEG-TS output takes a packet as it came, before the AAC filter: the muxer wants ADTS, or raw AAC with its header data, and
        puts H.264 into its own form itself. `resend_headers` is set at each cut so that every segment opens with its tables. One muxer runs for
        the whole connection, so the packet counters carry on. What fits is asked of `mpegts_video_copy_supported` and its audio twin; sound
        that does not fit is left out with a warning.
      - `LiveSession` has one `LiveWindow` for each container; asking for one makes it wanted until the session ends. `playlist` and `object` take
        the container. `LiveSessions` stays keyed by channel, but `watch(id, container)` makes it wanted at once: a client that waits for
        `stream.ready` asks for no playlist, so nothing else would. Each fMP4 output has its own AAC filter, which gives the header data only
        with its first packet.
      - Refused: turning finished fMP4 segments into MPEG-TS on request, since each would restart the packet counters; and a second session
        for the channel, since that is a second connection to the source.
    - *Ready.* `stream.ready` is true once the playlist lists a segment that can be fetched, and stays so while the source reconnects (state
      `connecting` again). A client hands the address to its player only then, since native players take a 500 as final.
    - *Ended.* An ended or expired session still answers its owner's `GET`, state `ended` with the reason, for 5 minutes, then 404. It counts in
      no limit. Players hide the HTTP status, so this is how a client learns why the picture stopped.
    - *What counts as watching.* Any request on the session, `GET` included, keeps both the viewer's session (120 s) and the channel (30 s).
      Without one the channel ends after 30 s if nobody else watches it, so a silent pause longer than that ends it. `GET` must therefore call
      `LiveSession::join()`.
    - *Also in the answer:* `stream.close_url`, and `stream.hold_ms` (`streaming.segment_timeout_ms`, 6000 by default).
    - *Codes*, each its own: 404 `live_channel_not_found` (this node does not list it; another may), 422 `live_channel_refused`, 503
      `live_try_later` with `Retry-After`, 503 `live_disabled`, 429 `account_session_limit` with `kind: live`, 429 `resource_limit`. All carry
      `scope`, `node_healthy` and `alternative_may_succeed`. The stream itself never answers 503, which Core takes as final.
    - *Already so in `LiveWindow`:* a segment stays for 66 s after it leaves the playlist (less only when memory is short); media and
      discontinuity sequences; the date and time on every segment. A reconnect stays a discontinuity, since codecs and timestamps may change.
    - *Not known until tried on a television:* discontinuities, a playlist without an end, interlaced video.
  - **Written and wired 2026-12-26 in `src/live/live_api.*`, build queued.** Decided while writing:
    - Creation holds the API's lock from the count to the insertion, so there are no reservations as films have: `watch()` never waits for the source.
    - A refusal of one container says `alternative_may_succeed: true`, so a client tries the other; a channel refused altogether says false.
    - Listing one's sessions does not count as watching, since it names none of them. An ended session is not listed.
    - A deleted or closed session is 404 at once; only one that ended by itself is remembered for 5 minutes.
    - The answer's facts are under `tracks`.
    - Every refusal whose scope is the node says `alternative_may_succeed: true`, since another node may accept: the two limits, an unlisted channel,
      try later, disabled. The codes shared with films must mean the same.
    - No `Idempotency-Key` on creation (asked by Core, 2026-12-26): a repeat shares the source's one connection and starts no encoder, so a lost
      answer costs one of the account's places for 120 s and nothing else.
    - The limits are the films' settings, so they follow a reload as the films' do. A lower limit ends nobody.
- **The configuration (written 2026-12-26, not built).** `live.channels` (1..64, default 4) and `live.sources[]` with `name`, `enabled`,
  `socket` and `settings`. Decided, with reasons:
  - `socket` defaults to `/run/macha-live/http.sock`, the packaged plugin's, not to a path made from the source's name: one plugin
    unit serves several sources, each on a connection of its own (its unit accepts 4).
  - `settings` goes to the plugin unread, as JSON. A plain scalar that is a JSON number, `true`, `false` or `null` is that, and all else is
    text, so `yes` and `0042` in a header stay as written. It may hold a cookie, so it is never logged.
  - The rules for a name and a socket's path are the live classes' own (`live_source_name`, `SocketPluginProcess::can_reach`).
- **The wiring.** `LiveInputs` (`src/live/`, written 2026-12-26, its build queued) owns the live parts of a node: `LiveChannels`, a
  `LivePluginSource` with a supervised thread for each input, `LiveSessions` with `live.channels` supervised workers. `stop()` ends the
  sessions, then the plugins. It calls each source's `finish()` itself after the join, since a thread waiting out a fault never would.
  Each source keeps at most 8 MiB of guides and graphics. Its place in the root:
  - `NodeServices` holds the `SocketPluginProcess`es and a `unique_ptr<LiveInputs>`, there only when a source is enabled; started
    after streaming, asked to stop with it and stopped before it. Its lifecycle notes come only when it is there.
  - `LibavIngest` is compiled into the executables, not into `macha_core`, so `main` makes it and hands it down as a `LiveIngest*`,
    the last parameter of `Service` and of `NodeServices`. Not in `ServiceInstruments`, which production leaves empty. Sources
    configured with no ingest is an error at construction.
  - The live classes take a `Logger&`; the process has the static `Log`, whose logger a reload replaces. `ProcessLogger`
    (`src/log.hpp`) passes to `Log`, so a reload's level reaches the live parts.
  - A `live` change on a reload (`src/service/service_config.cpp`) takes effect at restart, with a WARN that says so and never prints settings.
  - Tests: `test_node_services.cpp`, a node with a source whose socket nobody listens on starts, lists nothing and stops; one with
    no source on has no live part; sources with no ingest are refused. The reload's WARN has no test yet.
- **The API for the channel list (design, 2026-12-26; announced to Core, the phone client and Tizen; the protocol's new fields are written, the rest is not).** All reads, role
  `media_viewer`, and `503 live_disabled` with no source on. It says what this node's own sources list; other nodes may list others.
  - `GET /api/v1/live/channels` answers `{revision, time_ms, total, offset, items, next_cursor}`. An item: `channel_id`, `source`, `name`, `number`,
    `group`, `logo_url`, `available` (its source is up), `now` and `next` (programmes, or null). Parameters: `source`, `group`, `name_prefix`,
    `sort` (`listed`, the source's own order and the default; `number`; `name`; reversed by a leading `-`), `limit`, and `cursor` or `offset`;
    or `ids`, up to 100, in the order asked. Names compare as the catalogue's titles do (`TitleCollator`); `number` by its numeric parts,
    so 5.1 < 5.2 < 5.10, and a channel without one is last under both directions.
  - `GET /api/v1/live/channels/{id}` is one item. `GET .../{id}/guide?from_ms=&until_ms=` gives the programmes that touch that span, by start,
    paged; by default from now to the end of what is known. `GET .../{id}/graphics` gives the graphics as they stand, with their times.
  - `GET /api/v1/live/groups` gives `{group, channels}` for the group filter. Not under `channels/`, where an id goes.
  - `GET /api/v1/live/changes?since=<revision>&wait_ms=` is the change feed: `{revision, reset, channels, guides: [ids], graphics: [ids]}`. `channels` is
    true when the list itself changed. It is held (the HTTP server's deferral, no thread) until something changes or `wait_ms` (at most
    30000) is over, then answers with nothing changed. `reset: true` means read all again: the node restarted, or `since` is not its own.
    One feed for all channels: a client follows a score and the list with one request.
  - Reasons: a revision is the node's start and a counter, kept for each channel's guide and graphics, so no log of changes is needed and
    `since` never grows too old. `now` and `next` are the server's work, since clients would else fetch every guide to draw one list; they move with
    the clock and not with the revision, so a client reads its visible page again when the first `now` ends.
  - **Settled with Core, the phone client and Tizen, 2026-12-26; this wins over the lines above.**
    - *The guide of many channels:* `GET /api/v1/live/guide?from_ms=&until_ms=` with `ids` or the list's own filters, sort and paging, grouped by channel:
      `{channel_id, revision, known_until_ms, programmes}`. `known_until_ms` is the end of the last programme the source gave, null when it gave
      none, so "nothing scheduled" and "not known" differ. The one-channel guide has the same shape.
    - *A programme:* `programme_id`, `start_ms`, `end_ms` (its real times, also outside the span), `title`, `subtitle`, `episode`, `description`, `category`,
      `artwork`, `live`, `repeat` (true, false or null where the source does not say). The plugin protocol gains `id`, `subtitle`, `episode`, `live` and
      `repeat`, all optional. Without an `id` from the source, the channel and start time make it, and it changes if the start moves.
    - *Pictures:* `logo` and `artwork` are `{source_url}`. `url` is only ever an address the node serves, absent until the node can; serving them is
      an addition of its own, wanted by web (https) and iPhone (no plain http), in the sizes film artwork has.
    - *The change feed:* an optional `ids` (at most 100) wakes the caller for those channels only. `guides` and `graphics` hold at most 100 ids each;
      past that `guides_all` or `graphics_all` is true. Changes are gathered for 1 s before an answer, so constant change cannot make a client loop.
      Any smaller `wait_ms` is kept, 0 answers at once (an old television cannot abandon a request, and asks for about 10 s).
      `available` changing is a change of the list. The guide and graphics answers carry `revision` too. The client chooses `wait_ms`, at most 30000.
    - *`now` and `next`:* read again at the earliest `now` end or `next` start on the page, spread a little by the client.
    - *Finding a place:* `around=<channel_id>` answers the page that holds the channel, under the same sort and filters, with its `offset`; `available=true` leaves out
      channels whose source is down. `number=<n>` answers every match: exact ones first, then `5.1` and `5.2` for `5`, each with `exact`.
    - *One node's list:* the answer carries `node_id` and `sources` (`{source, available}`). The same source name on two nodes must mean the same source, so a
      `channel_id` holds after a failover; the documentation says so. **Not in the first version:** one node answering for the whole cluster, each channel
      naming the nodes that can play it. It is wanted (no node is special) and needs nodes to tell each other their lists; whether the answer can
      already say that others list other sources depends on what nodes exchange now: to check when writing.
    - Following a score in the background needs push, a design of its own; nobody asks for it now.
- **How the channel list is built (decided 2026-12-26):**
  - A class of its own, `LiveChannelsApi`, answers `/api/v1/live/channels`, `/groups`, `/guide` and `/changes`; `LiveApi` keeps `/sessions`. They share no
    state: one reads what the sources listed, the other owns viewers. It is handed the channels (null: `503 live_disabled`), the services' one
    `TitleCollator`, a wall clock as a function (`now` and `next` are wall time; `TimeSource` is steady only) and the node's id.
  - A pure order (`src/live/live_channel_order.*`): each sort is a key compared by bytes, then the channel's listed place, ascending under both directions.
    A cursor carries the sort, the key, the place and the collation's version; another version is `stale_cursor`, as in the catalogue. It is built once for each
    revision of the list and kept, since a node may list 20,000 channels and their collation keys are too dear to make for each request on a Pi.
  - `LiveChannels` keeps one counter, and its value at the last change of the list (channels or `available`) and of each channel's guide and
    graphics. The same content sent again moves nothing, or a plugin that repeats its list would wake every client.
  - A revision told to clients is `<epoch>.<counter>`, the epoch drawn at each start, so one from before a restart is known. Every answer takes the revision
    before it reads anything: a change in between is told again, never missed. A channel new to the list counts as changed in its guide and graphics,
    since one that went and came back has lost them. Each guide also carries the revision of its own last change, so an unchanged one can be skipped.
  - `around` gives the page of the usual pages (`limit` long, from 0) that holds the channel; one the filters do not keep is `404 live_channel_not_found`.
  - `number=` sorts by number, where the number itself always precedes those under it; another `sort` beside it is refused.
  - The guide of many channels has a page of 50 channels by default and 100 at most, since each may have 2,000 programmes. The guide of one is not paged: its
    span bounds it. `programme_id` is `<channel_id>/<id>`, or `<channel_id>@<start_ms>` without an id.
  - A sort goes by at most 512 bytes of a name's key, which bounds the cursor; names alike that far keep their listed order.
  - The new programme fields are optional in the protocol, so a plugin written without them still works. From XMLTV: `sub-title`; `episode-num` only
    when it is `onscreen` or names no system, as the others are for programs to read; `live`; `previously-shown` is a repeat, `new` and `premiere` are not one.
- **How the change feed waits (decided 2026-12-26):** `LiveChannels` wakes who waits once, at the next change, with nothing locked; a waiter is kept only as long as
  its request, so clients that time out leave nothing behind on a quiet node. Woken, the request is parked again for the second in which changes are gathered,
  also when changes were there on arrival, so a source that never rests costs each client one answer a second at most. A wait never outlasts its
  `wait_ms`. With `ids` a change of the list still ends the wait: the channel followed may be what went. Past 100 ids the array is empty and `..._all` is true.
  An answer with `reset` also says `channels`, `guides_all` and `graphics_all`, so a client that only looks at those does right.
- **Added to watching, asked by Tizen, 2026-12-26: written, unbuilt** (`build/scratch/places-tree`, on top of `playback-tree`; what it does is in
  `docs/streaming.md`, "Watch a live channel"). Decided while writing:
  - `wait_ms` is held 20 s at most, not the 30 s first told to clients: a channel nobody has asked for in 30 s is left, so a wait that long could end the
    channel it waits for. More is taken as 20000, so a client that sends 30000 is answered sooner and asks again.
  - The wait ends when the stream is ready or the session has ended, not at every change of `state`: the first segment is what makes it `live`, and a
    reconnection gives the client nothing to do.
  - The first three segments of a connection may be 1 s long; after a reconnection too.
- The catalogue merges each plugin's channels under `/api/v1/live/channels` (namespace in the path, server-sorted,
  paged, change feed as for the catalogue lists); graphics on `/api/v1/live/channels/{id}/graphics`, with a
  change feed so clients follow a score without polling.
- Plugins are configured in the cluster and adminable, like the article list.

## Recording (design, 2026-12-24; written for 0.98.0, not built)

The order it answers (the maintainer, 2026-12-24): no node special, no permanent role special. It follows torrent requests
(`docs/metadata.md`), which already have a replicated record, a claim with an epoch and a merge that needs no operator. It
differs where live does: what is missed cannot be fetched again, so takeover is quick and what was recorded is kept.

- **The record.** One per recording, in cluster metadata: `id`, source and channel, start and stop (UTC), the programme's
  title and description as they were when it was asked for, `desired` (record, cancel), the claim (epoch, node, when), the
  state (`waiting`, `recording`, `finishing`, `completed`, `failed`), the parts, and the file at the end. Any node takes the request.
- **Who records.** A node with that source's plugin and staging room. Nodes rank a recording alike, and each waits its place in the
  ranking before claiming, so healthy nodes do not race. Claims are made a little before the start, not days ahead.
- **Takeover.** Membership says a node is gone; nothing beats a heartbeat into the metadata. The next node claims, with a
  higher epoch, when the holder has been unreachable for 10 s (a torrent's is 10 minutes). A holder that is up but cannot open or
  keep the stream gives its claim up and says why, so a node at another site can try: a camera on one site's LAN is only
  reachable there. A node that gave up is ranked last for that recording until every other one has tried.
- **Parts, not one file.** The holder writes what the ingest gives it as parts of about 60 s in MachaDFS, out of the
  library's sight, named by recording, epoch, node and number. A lost node costs at most the part it was writing and the takeover's
  delay. No name is ever written twice, so two holders in a partition cannot harm each other. One metadata commit a part.
- **Finishing.** The holder joins the parts into one MP4 by copy, binds it in the catalogue, then deletes the parts. Where two epochs
  cover the same time it keeps one and cuts at a keyframe. Two connections share no timestamps, so epochs are lined up by the
  wall clock: a join may repeat or miss a few seconds, and a gap is written in the record, never hidden. A change of codec or
  picture size starts a second file.
- **Merging.** Cancel is final; the later epoch holds the claim; parts are a union; a state never moves backwards in an epoch; removal
  wins, with the seven-day tombstone. If both sides of a partition finished, the file that covers more time is kept (then the lower
  object id), and the node that wrote the other deletes it.
- **Schedules.** A schedule is a record of its own (a channel with a weekly time, or a channel with a title to match in the guide). Any
  node may expand it: the recording's `id` is derived from the schedule and the start, so two nodes doing it make the same record.
  No node is the scheduler.
- **Space.** A recording stops being claimed, and ends early with what it has, at the same staging limit as a torrent.
- **Format.** The snapshot and delta gain a collection, so a new format of each, written only once a recording or schedule exists.
  A 0.97.3 node cannot read it, as with `MCAT0024`: the release notes say so.
- **IoC.** The deciding part is plain logic (records, membership, the time in; claims and actions out), tested without a cluster. The
  recorder takes a clock, the metadata port, the file port and the session owner; the composition root wires them.
- **Tests, red first:** the holder dies and another carries on with the earlier parts kept; the holder cannot reach the source and
  gives up; both sides of a partition record and one file is left; a cancel beats a claim in either order of merging; two nodes
  expand one schedule into one recording; a gap is in the record; no space ends it with what it has.

**Settled by the maintainer, 2026-12-24 (question dialog):** takeover after **10 seconds**, not the 30 proposed; padding of **1 minute
before and 5 after**, changeable for each recording; "Make a new role for it": recording has a role of its own, not the right to add
a torrent. **Pause (2026-12-25): "Yes, with the role only"**: pausing a channel nobody records starts a temporary recording, up to 2 hours,
deleted when its viewer leaves, and needs the recording role. Without the role, pause reaches as far back as the live window. 10 s is
shorter than `dead_after` (30 s by default), so takeover needs a sign of its own that the holder is gone. The three checks in the code follow.

**Checked, 2026-12-26: membership cannot tell in 10 s.** Peers beat every 5 s and `Membership::active()` and `directly_reachable()` both go by
`dead_after`, 30 s by default. Lowering that for the whole cluster would move everything else that goes by it, so a recording has a sign of its own:
**the nodes next in its ranking ask the holder, every 2 s, over the control class, whether it still holds it, and claim after 10 s without an answer
(decided by Macha, 2026-12-26).** Nothing is written into the metadata for it, only nodes that could take over ask, and the answer can carry
the progress the API shows. A holder that answers "no" is taken over from at once.

**Checked, 2026-12-26: parts can be kept out of the library by their name.** A scan takes only files under a provider's roots whose extension the
provider accepts (`accepts_path`), and `.part` is none of them, even with `/` as a root. **Parts are
`/.macha-recordings/<recording>/<epoch>-<node>-<number>.part` (decided by Macha, 2026-12-26).** Nothing in `src` hides a path from a listing today: the
viewers' listing (`src/api/files_api.cpp:127`) is to leave that directory out, the management one (`src/api/manage_api.cpp:1491`) and the mount show it,
so that an operator can see what takes the space.

**Read, not measured, 2026-12-26: a commit a minute looks cheap.** Since 0.90.2 a commit waits on no peer; its stages took under 80 ms on node-f (`CHANGELOG.md`),
and the catalogue's import commits 80 to 297 ms on node-c. The "costs seconds" in `torrent_request.hpp` is older than that. Measure
one recording on a node before the release all the same. Progress stays out of the metadata.

**The record is written, unbuilt, 2026-12-26:** `src/live/recording.{hpp,cpp}`, `tests/test_recording.cpp` (11 cases). Decided by Macha while writing it:
- **Parts are not in the record.** Their file names carry epoch, node, number, start and length (`recording_part_name`), so the files are the list. A record
  that grew by a part a minute would be sent whole each time, and the files already merge by path.
- **What a holder finished is kept apart from the state** (`result`). Otherwise a file finished on one side of a partition would be forgotten for a later
  holder still recording on the other. The later holder's join takes an existing result in as it takes parts. Of two, the one covering more time.
- **Each group of fields written together is joined by itself**, the greater taken whole, so the order of merging never shows.
- A cancel means "throw it away"; to stop early and keep it, the stop time is changed.

**The schedule's record is written, unbuilt, 2026-12-26:** `src/live/recording_schedule.{hpp,cpp}`, `tests/test_recording_schedule.cpp` (6 cases). A weekly
time is a day mask and a minute by the clock of a named time zone, which the client gives, so that it keeps its hour when the clocks change. The zone is
resolved through a port when a schedule is expanded. The recording's id is a hash of the schedule's id and the start.

**The deciding logic is written, unbuilt, 2026-12-26:** `src/live/recording_decider.{hpp,cpp}`, `tests/test_recording_decider.cpp` (15 cases, several nodes over one
set of records, or two sets while apart). Decided by Macha while writing it:
- Claims are made from 45 s before the padded start and streams opened 10 s before it. Turns are 2 s apart in the placement's rendezvous order. A node
  without the source or room lets its turn pass, so no node need know what the others have.
- Silence is 10 s **and** four questions unanswered, so a node that was itself stopped does not blame the holder.
- A holder that restarted claims again under a new epoch, as no part's name may be written twice.
- Giving up is a refusal at the claim's own epoch: the claim stays in the record, as an emptied one would come back from the other side of a merge. The
  node goes to the end of the line and tries again after 10 s for each epoch so far, at most a minute.
- After the end any node may take over, as joining the parts needs no source. One nobody could record is claimed then too, and ends as failed.
- The work given out is the whole of what a node should be doing, each pass, so nothing is lost by a missed event.

**Expanding schedules is written, unbuilt, 2026-12-26:** `src/live/recording_occurrences.{hpp,cpp}`, `src/live/zone_offset.{hpp,cpp}` (ICU, already linked, as Apple's library
has no time zones in `std::chrono`), `tests/test_recording_occurrences.cpp` (9 cases). Decided by Macha while writing it:
- **A recording is made of a schedule only 2 minutes before its first second**, not days ahead, so a schedule may change or go with nothing to take back. What is
  to come is worked out for the API when asked. One time is left out by making its recording early, and cancelled.
- So a tombstone of a scheduled recording must outlive its time as well as the seven days: to be kept when the erasing of old records is written.
- Nodes take turns of 2 s to make one, so they do not all write it at once.
- A programme the guide moves after its recording was made is still that recording, found by schedule and overlapping time. The recording's own times do not
  follow the guide yet; the padding covers a small move.
- A title is matched whole, whatever its case.

**The recorder's design (decided by Macha, 2026-12-26):**
- **It is one more viewer of the channel's session** (`LiveSessions::watch`), so a channel watched and recorded has one connection. A camera or tuner may allow no
  second one. While it records, its session counts as watched and is never ended to make room.
- It reads the window's segments themselves, not the playlist: `LiveWindow` and `LiveSession` gain a read of every segment after a number, each with its init
  segment, run, length and wall-clock start, and a wake for the next. One that fell out of the window before it was read is a gap.
- **The container is fMP4.** A part is its run's init segment followed by its segments, so it plays by itself. A new run starts a new part.
- A part is closed at 60 s, at a new run, and at the end. It is written to a local staging file as it comes and brought into MachaDFS whole when closed, as its
  name holds its length and memory must not hold a minute of picture.
- Ports: the watching, the store of parts (begin, append, commit under a name, list, read, delete) and the time. The composition root wires them.
- Pieces, in order: the window's read; the recorder; finishing (one MP4 by copy, epochs lined up by the wall clock, gaps noted); the store's adapter; the
  owner that runs the decider each second and asks holders over the control class; role, API, listing and docs; then pause over it.

**The window's read and the recorder are written, unbuilt, 2026-12-26:** `LiveWindow::next()`, `LiveSession::next()` (3 cases in `tests/test_live_window.cpp`), and
`src/live/recorder.{hpp,cpp}` (`Recorder`, port `RecordingParts`), `tests/test_recorder.cpp` (9 cases). Decided by Macha:
- 30 s without a segment and the recorder gives up, so that another node may try; a source that is down is tried each second for as long.
- A part that cannot be written or brought in is dropped, and the recorder gives up.
- Told to stop, it first takes what the window still holds. Past the recording's stop it writes nothing but stays, so a stop put later is followed.

**Finishing, first half written, unbuilt, 2026-12-26:** `src/live/recording_cover.{hpp,cpp}`, `tests/test_recording_cover.cpp` (5 cases): which parts make the
recording, each moment once, and the gaps. Decided by Macha for both halves:
- It stays with one holder's parts while they go on, then takes the one that reaches furthest. Up to a second is neither gap nor overlap.
- A part that overlaps the one before is joined from its last keyframe at or before that one's end: it repeats a moment rather than miss one.
- Gaps are closed up in the file's own time and stand in the record.
- A second file begins when the tracks or their codec setup differ in any byte, as an MP4 track has one setup.
- The joined file is written to local staging, its index at the end, and brought in whole. A crash loses only that work, as the parts are deleted last.

**Finishing, second half written, unbuilt, 2026-12-26:** the port `src/live/recording_join.hpp`, its libav adapter `src/live/libav_join.{hpp,cpp}`,
`tests/test_libav_join.cpp` (9 cases, in `macha-tests-runtime`). Decided by Macha:
- A part whose content cannot be read is left out with a warning and named in the answer; one that is damaged further on is kept up to the damage. A recording is not lost for one bad part.
- A part that cannot be fetched fails the whole joining, to be tried again: its holder may only be away, and the parts are still there.
- Pictures that are shown before the keyframe a part is cut at are dropped, as they cannot be decoded without what came before.
- A part may begin with sound from before its picture, as a broadcast stores sound late: sound goes on from where the sound before it ended, so no join leaves a hole.
- The length of a file is that of its picture, or of its sound when it has no picture.

**The store of parts, written, unbuilt, 2026-12-26:** `src/live/recording_files.{hpp,cpp}` (`RecordingFiles`), `tests/test_recording_files.cpp` (5 cases, over a real one-node filesystem).
A part is staged on this node's own disk, then copied in under a hidden name and renamed when whole. It also lists and opens parts, gives a directory to join in,
brings a joined file to its place and removes the parts. Decided by Macha:
- A joined file never replaces another: `EEXIST`, and the finishing picks another name. The very same content is not another.
- It is brought in through the recording's own directory, not beside its destination, where a scan would find it half written; the temporary name holds the node's id, as two nodes may join on two sides of a partition.
- An id that could be a path is refused, as it comes from the cluster's metadata.

**The finishing of one recording, written, unbuilt, 2026-12-26:** `src/live/recording_finish.{hpp,cpp}` (`RecordingFinish`), `tests/test_recording_finish.cpp` (7 cases). `safe_component()` moved
from `ingest.cpp` to `types.hpp`, as both name files after titles from outside. Decided by Macha:
- A file goes to `<root>/<title>/<title> <date> <time>Z.mp4`, the root a setting, the time that of its first picture in UTC, as a recording asked for by itself names no zone; a name that is taken gets ` (2)` and so on.
- Parts that could not be read leave a gap in the record, as if they had not been written.
- No parts, or none readable, is `failed` with `recording_empty`; anything else that goes wrong is `refused`, so that another node may try, as the parts are still there.
- Finishing again after a crash finds the file it left, by its media id, and makes no second one.

**The owner, written, unbuilt, 2026-12-26:** `src/live/recording_worker.{hpp,cpp}` (`RecordingWorker`), `tests/test_recording_worker.cpp` (9 cases), and its adapter
`src/live/recording_threads.{hpp,cpp}` (`RecordingThreads`), `tests/test_recording_threads.cpp` (4 cases). Each second it reads the records, decides, starts and stops jobs, has the
questions put, adds what the schedules make due, and writes all of it in one commit. Its ports: `RecordingRecords` (the metadata), `RecordingPeers` (nodes present, questions),
`RecordingJobs` (a thread for each job). It names no thread itself, so its tests need none. Decided by Macha:
- One job at most for each recording, as its parts are staged under its id: the joining begins only when the recorder has closed its last part.
- Recorders run together; joining and deleting go one at a time, as they are work for the disk and can wait.
- How a job ended is kept until the record says it, so a write that fails is made again. A failed write is warned of once and stops nothing that is being recorded.
- A job that ended without doing what was wanted (a discard that failed) is begun again after 30 s.
- A question is put without waiting for its answer, so a holder that is gone does not slow the turn.

**The questions between nodes, written, unbuilt, 2026-12-26:** `src/live/recording_questions.{hpp,cpp}` (`RecordingQuestions`, the adapter of `RecordingPeers`, and
`answer_recording_questions()` for the handler), `tests/test_recording_questions.cpp` (4 cases). Two message types on the control lane: `get_recording_claims` (564) and
`recording_claims_reply` (640), so `src/cluster/{net.hpp,message.cpp,dannan_bridge.cpp}` and `tests/test_dannan_bridge.cpp` belong to this layer too. Decided by Macha:
- All the questions for one holder go in one call. Nothing waits for it: the worker collects the answers that have come at each turn, so there is no thread and no call back into the worker.
- A call ends after `silent_for` (10 s). A new one may go out while an older is under way, so one lost call does not make a holder silent.
- An error, a reply that cannot be read or a holder that is not in the cluster is no answer, never a "no": only a holder that says so has let go.
- The route is not bound yet: that comes with the wiring in `node_services`, to `RecordingWorker::holds()`.

**The role and the listing, written, unbuilt, 2026-12-26:** role `recorder` in `src/auth/users.{hpp,cpp}`, its routes in `Service::required_role`
(any change under `/api/v1/live/recordings` and `/api/v1/live/schedules`), `tests/test_users.cpp`; the viewers' listing of the root leaves out
`/.macha-recordings` (`src/api/files_api.cpp`, `tests/test_availability.cpp`); `docs/files.md`, `docs/management.md`, `macha.yaml.example`. Decided by Macha:
- The role implies `media_viewer` as the others do, and none implies it: the maintainer asked for a role of its own.
- A `root` account founded before it does not have it: an account with `manage_users` grants it. Release note, and a word to the clients.

**The recordings' API (design, decided by Macha, 2026-12-26; written for 0.98.0, not built; sent to Core, the phone client and Tizen the same day, answered the same day; what they asked for is settled below).** A class `RecordingsApi`
(`src/live/recordings_api.*`) over `RecordingRecords` (which gains a write of schedules), the channels, `ZoneOffset`, a wall clock and a maker of ids. Reads are
`media_viewer`'s, changes `recorder`'s.
- `GET /api/v1/live/recordings?until_ms=` lists by start, paged: the records that are not removed, **and the times schedules stand for that have no record yet**,
  under the id their recording will have and as `waiting`. A client sees one list and need not know when a record is made. `until_ms` bounds those to come
  (14 days by default, 60 at most). Times by title are those in this node's own guide.
- An item: `recording_id`, `channel_id`, `channel_name`, `title`, `description`, `schedule_id`, `temporary`, `state`, `start_ms`, `stop_ms`, `pad_before_ms`, `pad_after_ms`,
  `node_id` (who records it), `error`, and once there is a result `files` (`path`, `media_id`, `start_ms`, `duration_ms`, `size`) and `gaps`.
- `POST /recordings` takes `channel_id`, `stop_ms`, and optionally `start_ms` (now), `title` (the programme on at the start, else the channel's name), `description` and
  the two paddings (1 and 5 minutes). At most 24 hours, and each padding too. The same channel and times asked for again answer the recording there is, so a
  retried request makes no second one. A channel this node does not list is `404 live_channel_not_found`, of node scope: another node may.
- `PATCH /recordings/{id}` changes times and paddings only. Stopping early and keeping it is `stop_ms` now with no padding after. `409 recording_ended` once its padded
  end is past, since the joining may have begun; `409 recording_started` for a new start once it began.
- `DELETE /recordings/{id}` takes it off the list. One not ended is cancelled and nothing of it kept; of one that ended the file stays in the library, where a manager
  deletes it. `cancelled_unix_ms` beside `removed_unix_ms` tells the two apart, for a file finished in the same moment. On a time to come it writes that
  recording early, cancelled and removed: that is how one time of a schedule is left out.
- `GET`, `POST /api/v1/live/schedules`, `GET`, `PATCH`, `DELETE /schedules/{id}`: `kind`, `channel_id`, `title`, `enabled`, the paddings, and for `weekly` `days`, `start_minute`,
  `duration_minutes`, `time_zone`. Deleting one leaves the recordings already made of it.
- A changed time or rule is stamped later than the one it replaces, whatever the node's clock says, or the merge would keep the old one.
- The records keep the source's name and the source's own channel id apart; the API speaks only the global `source:channel`, split at its first colon, since a source's name has none.

After the clients' answers (Core, the phone client, Tizen, 2026-12-26), decided by Macha. Where this differs from the points above, this holds:
- The list takes `from_ms` and `until_ms` (what overlaps the span, padding included), `state` (repeated), `channel_id` (repeated) and `sort=start|-start`, and says `time_ms`.
  Finished recordings pile up, and one screen wants the next first, another the newest first.
- `POST /recordings` takes a `programme_id` in place of the channel and times: times, title, subtitle, episode, description and artwork then come from this node's guide.
  The same programme asked for twice is one recording, even if the guide moved it. With no `start_ms`, one under way or due on that channel with the same stop is the
  same request, so a retried "record now" makes no second one.
- `PATCH` takes `{"stop_now": true}`: the node's clock decides, with no padding after. A television's clock can be minutes out. `PATCH` works on a time to come, as `DELETE` does.
- The record gains `programme_id`, `subtitle`, `episode`, `artwork_url` and `requested_by` (the account's id: any recorder may cancel any recording). The item shows them, the
  artwork as `{source_url}`, and `schedule_kind` beside `schedule_id`.
- `error` is `{code, message}`. While a recording waits it is the latest refusal of a node that tried. Nothing is tried before its time, so it is no forecast.
- Schedules: `time_zone` is an IANA name and optional, the answering node's own by default, and always in the answer; `days` are 1 (Monday) to 7; by title, a
  `programme_id` gives the channel and the title.
- `/api/v1/live/changes` gains `recordings: true` when a recording or a schedule changed. Written after the API, with the wiring.
- Not in the first version, and said so in the docs: watching a recording before it ends; how much has arrived so far (only the holder knows); a warning that recordings
  overlapping in time may not fit (`live.channels` is each node's own).
- Release note: a role editor that sends only the roles it knows would take `recorder` away again.

Written of it, unbuilt: the record's new fields (`recording.*`), `coming_recordings()` and `describe_recording()` (`recording_occurrences.*`; `due_recordings()` is now a filter over
the first), `live_programme_id()` (`live_protocol.*`, used by `live_channels_api.cpp` too), the port `RecordingRecords` in its own `recording_records.hpp` with
`write_schedules()`, `icu_local_zone()` (`zone_offset.*`), and the tests of these. Rules for `RecordingsApi` itself, decided by Macha:
- It takes the records, the channels (null where there is no live source: it still lists), this node's id, `ZoneOffset`, the local zone's name, a wall clock and a maker of ids.
  The records and `coming_recordings()` make one list, and `PATCH`, `DELETE` and the search for a recording asked for twice all work on that list.
- "Ended" for `DELETE` means a result or `failed`; anything else is cancelled as well as removed. A `removed` record is `404 recording_not_found`.
- A new recording or schedule is refused at half of `max_recordings` or `max_recording_schedules` (`409`), tombstones counted: the decoder refuses more than the whole, and two
  sides of a partition can each add. The adapter of the records must hold the worker's own to the same.
- The page's key is the start in fixed width, then the id; the cursor names its sort, and is `400 bad_cursor` in the other.
- Starts at most a year ahead; a recording and each padding at most a day.
- With no `start_ms` the padding before is 0, or a recording asked for now would report its first minute as a gap.
- Without `until_ms` every record is listed and schedules are followed for 14 days; with it both end there, and schedules are never followed past 60 days.
- An ended recording never answers a new request: one that failed may be asked for again while its programme is still on.
- `stop_now` within the padding before keeps what has arrived: the padded start becomes the start. Before that it is `409 recording_not_started`.
- `PATCH` of a schedule changes neither `kind` nor `channel_id`; the same rule posted again is judged without its paddings and `enabled`. Schedules are listed in the order made.
- A field the API does not know is a `400`, so a misspelt one is not silently dropped. One lock over a change's look and write, so two requests at one node make one recording;
  two at two nodes may make two, which the list shows.
- A failed read or write of the records is `503 recordings_unavailable`, of node scope.

`RecordingsApi` is written too, unbuilt: `src/live/recordings_api.*`, `tests/test_recordings_api.cpp` (11 cases), `docs/streaming.md` ("Record a live channel"),
`docs/api.md`, CHANGELOG. Not bound in the service yet.

The change feed's `recordings` is written, unbuilt: `LiveChannels::recordings_changed()`, told by `/api/v1/live/changes` whatever `ids` are asked for. Who calls it
comes with the wiring. A node with no live source answers the feed `503 live_disabled`, so a client there reads the lists again itself.

**Next:** the adapter of `RecordingRecords`, which waits for the metadata: `src/metadata/metadata.{hpp,cpp}` stays untouched until the small rule is on this branch: it changes them too and comes by cherry-pick, which
an uncommitted edit there would stop.

**Then both collections in the snapshot and delta.** Read 2026-12-26, the places that follow `torrent_requests`:
- `metadata.cpp`: `snapshot_resident_bytes` (~173), `encode_snapshot_v14` (~771 to 836) and `decode_snapshot_v14` (~941 to 970), `decode_snapshot`'s magics, `encode_metadata_delta`
  (~1009 to 1166), `decode_metadata_delta` (~1178 to 1415), `metadata_delta` (~1592), `apply_metadata_delta_in_place` (~1712).
- `metadata_merge.cpp:354`, which joins with an empty base, so a record erased on one side after its grace comes back from a branch still holding it, tombstone and
  all: harmless, it is erased again.
- The snapshot: SM19 followed by the two collections (SM19's batch count may then be zero, which its reader refuses today). The delta: DLT11 followed by
  their changes and erasures. Each is written only while a recording or schedule exists or changes. `docs/metadata.md` says what every node must read.

## Sources and responsibility

The maintainer, 2026-12-23: a Camel Live plugin "needs to work with the interface camel uses. The DRM subject is on
the user, not us, same as torrent." What a user points a plugin at is the user's responsibility, as with torrents.
Macha itself never circumvents DRM or other technical access controls: a plugin reads what a source openly serves.

## Camel Live: not planned (held for the maintainer)

Read 2026-12-23 (public pages only, no browser): camel1.tv serves its match list as server-rendered HTML (teams,
league, round, status, score in each match link; team logos through `/api/imgproxy/s`); no list API, player or stream
URL was visible without running its scripts. Its own About text says its broadcast signals are "collected by users or
aggregated from search engines" and "sourced from the Internet". That makes it an aggregator of other parties'
streams of rights-held leagues (Premier League, LaLiga, Champions League), not a broadcaster. Unlike BitTorrent, a
general protocol, a plugin written for this one site exists only to pull those streams. Claude declined to plan it and
said so to the maintainer; the generic `hls-url` plugin and the plugin protocol stay planned.

## Generic HTTP plugins (the maintainer, 2026-12-23: "Build generic plugins for HTTP based sources")

One plugin program, `macha-live-http`, configured per source; nothing in it names a site. Its configuration comes in Macha's
`hello`, as `config`, since the sandbox leaves it no file to read.
- **Configuration, as written:** `name`; `channels` with `url`, `headers`, `refresh_seconds` (3600); `guide` with the same
  (21600; without a `url` the one the list names is read); `streams.headers`, which win over the list's own. Each section's
  headers go only with its own requests, so the list's cookie is not sent to the guide's or a stream's server.
- **Refreshing, as written:** only what changed is said. A failed read keeps what is held and is tried after 60 s, doubling up to
  the interval. The guide is read for 8 days and read whole once a day even when unchanged, or its later days would stay missing.
- **Channels:** an M3U/M3U8 channel list by URL (`#EXTINF` with `tvg-id`, `tvg-name`, `tvg-logo`, `group-title`), or
  a JSON document by URL with a field mapping (JSON Pointer per field), or an HTML page with a CSS-selector mapping.
  Refreshed on an interval with ETag/If-Modified-Since; the last good list is kept.
- **Guide:** XMLTV by URL (gzip accepted), matched on `tvg-id`; or the same JSON/HTML mapping per programme.
- **Text and graphics:** a JSON or HTML endpoint per channel polled at its own interval (score, status, table), mapped
  to Macha's graphic kinds; images by URL, fetched through Macha's artwork path.
- **Streams:** HLS (live media playlists, master playlist variant choice), MPEG-TS over HTTP, and Icecast/HTTP audio;
  per-source headers (User-Agent, Referer, cookies from config); AES-128 HLS segments as the playlist serves them.
- **Tests:** a fake HTTP server in the plugin's tests serving each format, including a live playlist that slides.

## Order

The maintainer, 2026-12-23 (question dialog): after the catalogue lists and artwork, ahead of the rest of 0.98.0. The
channel list reuses their sort, paging and change feed. Red tests first, starting from the fake `LiveSource`.
