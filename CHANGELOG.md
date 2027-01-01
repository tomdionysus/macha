# Current release

## Unreleased

- Built on Dannan 0.13.1 (from 0.12.4) and Dagda 0.6.1 (from 0.5.0). Install both first: `libdannan0.13` (0.13.1 or
  later) and `libdagda0.6.1`. A write that leaves a replica without its copy is now owed and paid when that node
  returns, and a split no longer holds a commit, a survey or a stop on a peer that never answers. A node now forwards
  circuits for peers that cannot reach each other directly (Dannan's relay, on by default). A founding node no one can
  dial is still refused at start, and a peer is still never forgotten before it could be declared dead (`forget_after`
  at least twice `dead_after`), each now set by Macha itself.
- Accounts: root's first password is set by the operator, never generated. Before a new cluster's founding node
  first starts, `macha-users <state_path> <cluster.key> init` asks for it (twice, echo off, at least 8 characters)
  and stores only its hash; a founding node with no accounts refuses to start and names that command. The node no
  longer writes a generated password in clear to `<state_path>/initial-root-password`. Upgrading changes nothing for
  a cluster that already has accounts; delete any `initial-root-password` file left from an earlier first start.
- API: catalogue lists are sorted, filtered and counted by the server. `GET /api/v1/catalogue/items` takes `sort`,
  `title_prefix`, `offset`, `title_from` and `ids`, and answers `root`, `total` and `offset`; without `sort` a list now
  goes by title (or by number or year within a set), where it went by `id`. Titles are ordered by ICU's root collation,
  without a leading article. Every item carries `added_ns`, `ancestors` and `references`. Search answers `total` and no
  longer minds accents, any script's case, or a leading article. `GET /api/v1/catalogue/shards` lets a client keep a copy
  of the catalogue and read only what changed. See [API conventions](docs/api.md#catalogue-lists).
- API: renaming a catalogue item with a `PATCH` of `title` alone now moves it in title order: `sort_title` follows when
  it was empty or equal to the old title. A `sort_title` someone chose is kept.
- Playback: a direct stream no longer stops after its player pauses reading for 30 s, which it does once it has
  enough buffered. A response body now waits for its reader for `catalogue.api.client_stall_timeout_ms` (5 minutes
  by default) from the last byte sent; reading a request keeps `client_io_timeout_ms`. A stream closed this way is
  logged as `HTTP stalled response closed`, with its peer, route and bytes.
- Playback: a film in an MPEG-TS file whose AAC sound is copied into fragmented MP4 now plays. It failed before its first
  segment.
- Playback: a transcoded film whose sound outlasts its picture no longer lists a last segment that is never made. The
  last segment runs to the end of the sound.
- Metadata: a head set aside because no node present holds its content is no longer dropped after
  `maintenance.garbage_grace_ms`. It is kept until the content arrives, and
  `diagnostics.metadata.heads_set_aside_since_ms` says since when. History is still compacted meanwhile.
- Fixed, in 0.97 and earlier as well: with `maintenance.collect_garbage` on, a node could release claims and delete
  objects while it held an accepted metadata head it could not count: one set aside, or one it cannot read. A file that
  only that head names could lose its data. Now nothing is deleted and no claim is released unless the node has exactly
  one accepted head and can read it. The log warns when such a head begins and ends, and `diagnostics.metadata` gains
  `collection_held`. While a head stays set aside or unreadable, the space of deleted files stays used.
- Playback: music and other sound without a picture is cut where its playlist says, in fragmented MP4 and in MPEG-TS.
  The playlist could list a last segment that was never made.
- Playback: a film whose sound begins after its picture no longer lists segments that are never made. Its first segment
  runs until the sound has begun.
- Live channels: a node lists and plays the channels of its live sources, each a plugin of its own, set under
  `live.sources`. The packaged plugin reads HTTP sources with a channel list and an XMLTV guide. Clients list, sort and search
  channels, read guides, follow changes, and watch over HLS in fragmented MP4 or MPEG-TS. See
  [Live channels](docs/configuration.md#live-channels), [Find a live channel](docs/streaming.md#find-a-live-channel) and
  [Watch a live channel](docs/streaming.md#watch-a-live-channel).
- JSON: a text nested more than 64 arrays and objects deep is refused as malformed.
- Management: `GET` and `PUT /api/v1/manage/catalogue/articles` read and set the articles, for the whole cluster.
- Upgrade: catalogue shards are written in a new format (`MCAT0024`), and the manifest in another (`MCROOT19`) once
  articles are set. While nodes are upgraded one at a time, a node still on 0.97.3 cannot read a catalogue written by
  an upgraded one: it goes on serving the catalogue it last read, refuses catalogue edits and collects no garbage
  until it is upgraded too. A node cannot go back to 0.97.3 once the catalogue has been written.
- Docs: [Packaging](docs/packaging.md) tells a sandboxed service that binds a path under the FUSE mount to restart
  with `macha.service` (`PartOf=`, `After=`); otherwise it keeps the connection that ended with the last Macha process.

## 0.97.3: unforeseeable multipart boundaries; the unit starts after the clock is set

- API: each `multipart/byteranges` response separates its parts with a boundary drawn from 16 random bytes. In
  0.97.2 the boundary was a hash of the body's size and the ranges asked, so anyone could work it out ahead of
  time. A stored file holding that line could then break the response into parts the client never asked for,
  against RFC 2046, which requires that a boundary not occur in the content. The case
  `test_the_multipart_boundary_cannot_be_foreseen` checks that two identical requests get different boundaries,
  each exactly as drawn. A short draw from the source fails the response rather than weakening the boundary.
- Packaging: `macha.service` starts after `time-sync.target` (`After=` only), so a node whose clock is set at
  boot by a time-sync daemon that waits for sync starts with the right time, for certificate checks and its
  own timestamps. As systemd advises for users of the target, the unit does not pull the target in itself.

## 0.97.2: seeks across split AC-3 frames play; byte ranges follow RFC 9110

- Playback: a seek in a file whose audio is cut across frames (an AVI muxed with AC-3 split between chunks) plays.
  After a container seek the decoder's first audio packet could be a partial frame, which it refuses as invalid
  data; that failed the seek's whole generation, so the old position kept playing. The packet is now dropped, as
  ffmpeg drops it, with one WARN per stream. The case `test_a_seek_into_split_ac3_frames_still_plays` seeks in
  a generated byte-timed AVI whose 700-byte audio chunks cut across AC-3 frames.
- API: byte ranges follow RFC 9110. A request naming several ranges is answered `206 multipart/byteranges`, its
  ranges in ascending order with overlapping and adjacent ones merged; it was refused `416`. A `Range` header in
  another unit, malformed, or naming more than 64 ranges is ignored and the whole body is `200`; it was `416`.
  `416 bad_range` is kept for a valid range set none of whose ranges lies in the body. An empty body ignores
  `Range`. This covers media content, conversions, direct play and every other ranged route.
- Docs: [the Ath map](TODO/2026-12-06-ath-map.md) maps Macha's filesystem, stored formats and their owners for the move
  into Ath.

## 0.97.1: the packaged node mounts FUSE

- FUSE: a node running as the `macha` user (the package) mounts. Macha keeps the mountpoint immutable
  while nothing is mounted there, and a user's mount goes through the setuid `fusermount3`, which refuses a
  directory the user cannot write; the flag is now lifted for the mount and set again once it is gone. A
  node running as root mounts directly and keeps it throughout, as before.
- Install from the tomcully.com apt repository: `apt install macha` brings Dannan and Dagda
  ([Packaging](docs/packaging.md)). Moving a node from a tarball install now names every path the `macha`
  user needs, the FUSE journal's directory and the configured secrets among them.

## 0.97.0: a Debian package; paused players resume; on Dannan 0.12.4 and Dagda 0.5.0

- API: a clear that would delete an owned source (a torrent payload) while some of its files failed to import is
  refused with `409 failed_files_present`, naming each failed file; the client clears again with
  `{"source": "keep"}` or `{"source": "delete"}`. Any other `source` is 400.
- API: `GET /api/v1/catalogue/media/{media_id}/segments` answers the stretches a viewer may skip (intro, recap,
  credits, preview), from the container's chapters; a book is `422 segments_not_applicable`. The stored profile
  records chapters (schema 4).
- API: `429 account_session_limit` and `429 account_transcode_limit` answer `scope: node` on a create, with
  `alternative_may_succeed: true`: each node counts only the sessions and entitlements it holds for the account, so
  another node may accept. A `PATCH` refused `account_transcode_limit` stays `scope: request`. Both were documented
  and answered as identical on every node, which they never were.
- Macha ships as a Debian package, `macha`, built by `tools/build-deb.sh` ([Packaging](docs/packaging.md)). The
  node runs as the `macha` system user, in the `fuse` group, with `/var/lib/macha` as its state directory and
  `CAP_LINUX_IMMUTABLE` as its one privilege; the unit is installed disabled. Its own library stays private in
  `/usr/lib/macha`. A node installed from a tarball moves to the package one node at a time, as that page says.
- The configuration is `/etc/macha/config.yaml` (it was `macha.yaml`); the package moves an existing
  `macha.yaml` there once. A node not running as root with `fuse.allow_other` on refuses the mount, with one line
  naming the fix, until `/etc/fuse.conf` says `user_allow_other`; the rest of the node keeps serving.
- The web client is served from `/usr/share/macha/dashboard` when `web.root` is not set and that directory exists.
- Built on Dannan 0.12.4 (from 0.11.1) and Dagda 0.5.0 (from 0.4.0). Install both first: `libdannan0.12` (0.12.4
  or later) and `libdagda0.5.0`. Dannan's transfer pool keeps a returning extent buffer over smaller idle ones,
  closing repair's remaining memory creep. RSA is refused across the stack: a cluster CA or node certificate must
  be ES256 or Ed25519, and TLS refuses RSA anywhere in a chain. A stream channel no longer delivers out of order
  when a gap's replay and a new message settle together.
- A player back from a pause longer than `pipeline_idle_ms` resumes. Its next fragments answered 404 and nothing
  restarted the pipeline; the first such request now restarts it at that fragment, and the resumed fragments join
  the player's buffer exactly. A transcode past its entitlement may be refused with 429 and its code. Status counts
  `pipelines_resumed`.
- Copied video is planned from its keyframes on every path. A session transcoding only its audio planned copied
  video on the encoder's fixed grid on every seek, so a source with GOPs longer than 4 s ran ahead of its playlist
  without bound. Every fragment now opens on a sync sample, remux included.
- A node that joins, or returns after missing sessions, is sent every session the others hold. A node refused
  tokens minted before it joined.
- FUSE: an idle file's inode holds no extent list, only a fingerprint of it; the list is loaded on open or read and
  dropped when the file goes idle (181 MB of a 793 MB heap peak on one node). Status counts
  `extent_lists_loaded` and `extent_lists_released` under `diagnostics.filesystem`.
- FUSE: a file written and renamed (rsync's temp-then-rename) just before a crash keeps its contents. When the
  crash came after the batch committed but before its per-operation markers, recovery recognised the batch but
  gave the file neither its committed path nor its entry; the first namespace adoption then took the file's own
  commit for replacement content and retired its writes as unlinked, publishing it empty.
- FUSE: the frontend no longer reports itself idle in the moment between a recovered publication leaving its
  wait for the first namespace adoption and being queued.
- Playback: a create replaying an idempotent creation still in progress takes the configuration before the
  creation's lock, so it can no longer deadlock against a session being deleted. Each waiting request answers
  with its own copy of a failed creation's error.
- JSON: a negative zero is written as `0`; written `-0` it read back as the integer 0.
- Import: a file in an extras folder goes under the title its folder names, never a film of its own.
- Matching: a film dated a year from TMDB's release is found; a title cut at its year loses the bracket the year
  opened; a track with no album tag is looked up by its recording; a release whose tags carry a format, disc or
  guest credit is found.

## 0.96.2: the allocator's own account of its memory

- The observation log records glibc's account of the memory it holds, summed over every arena, once a minute:
  `allocator_heap_bytes`, `allocator_mapped_bytes`, `allocator_in_use_bytes` and `allocator_free_bytes`.
  Resident memory on the live nodes is two to two and a half times the configured budget, and the excess sits in
  allocator arenas no other gauge counts; these tell memory in use from memory freed but kept.

## 0.96.1: episodes no longer filed as films

- `Show Season 1 Episode 02` and `S01 - E02 - Title` are read as episodes; both were imported
  under `/Movies` as films of their own.
- A running number before the series (`10 - Some Show S2e02`) is no longer part of its name, so
  each episode no longer starts a show of its own.
- A folder named for a bundle (`Some Show - The Complete Collection (1990-2007)`) gives the series
  without the description, and a span of years dates the series by its first.
- A file in a folder of extras is never an episode of a series named after that folder.

## 0.96.0: on Dannan 0.11.1 and Dagda 0.4.0; repair returns its memory

- Built on Dannan 0.11.1 (from 0.9.2) and Dagda 0.4.0 (from 0.3.3). Install both first:
  `libdannan0.11` (0.11.1 or later) and `libdagda0.4.0`.
- Repair no longer leaves memory with the allocator. 0.95.2 bounded what repair has in flight,
  but each transfer's buffers were freed into glibc's per-thread arenas and kept: a node of 8 GB
  climbed to about 1.5 GB resident. Dannan and Dagda now take transfer buffers from the node's
  pool and give them back, so blocks of an extent's size are reused, and repair holds within a
  few extents of where it began. No allocator setting is needed.
- The node's transfer-buffer pool is bounded at a third of `runtime.retained_memory_bytes` (256
  MiB at the default), the same budget it is charged to; repair's window stays under it.
- From Dannan: each node measures its peers' clocks, and one more than two seconds off against
  most of the cluster stops issuing hybrid-clock stamps until it is back; a stamp more than five
  seconds ahead of a node's own clock is not merged (one minute before).

## 0.95.9: 0.95.8's fixes without the catalogue envelope change

- API: the catalogue's errors, and the `404 not_found` for an `/api/v1` path no route claims,
  answer as they did before 0.95.7: `{"error": code, "message", "reason"?}`, further fields at the
  top level. 0.95.7's move to the common envelope returns in a release of its own once Core and
  every client have been told; this one carries 0.95.8's fixes to the live nodes first.

## 0.95.8: remuxed segments match their playlist; paused torrents stay paused

- Playback: a remux whose audio (or any stream) starts after the first planned segment
  boundary published segments one playlist entry out of step, and that stream played early. A
  boundary before every stream had started flushed the muxer, writing the moov without the late
  stream's start, and the moov flush that followed cut a fragment the plan had no entry for. Such
  a boundary is now carried without a flush, and the moov flush first drains the muxer's
  interleaving queue.
- Torrents: an intent older than the one a node has journalled no longer pauses or resumes the
  job; and a pass publishes journalled intents before it reads the cluster's requests, so a
  paused torrent no longer runs for one pass after every publish (the first after a restart
  among them).
- Torrent search: a provider whose API key file cannot be read no longer stops the node; it
  stays configured and every search reports why it gave nothing. A search hands out no
  reference that is already retired: it retires only earlier searches' references, and leaves
  out the rest of its own results once they fill the store. An indexer item that names only its
  info hash is reached through a magnet built from it.
- Tests for the remux and WebVTT paths, playback's mid-stream failure and start rollback,
  ingest's hint resubmission, and the torrent coordinator's intents.

## 0.95.7: the catalogue answers errors in the API's common envelope

- API: every error from the `/api/v1/catalogue` routes is `{"status": code, "error": {"code",
  "message", "reason"?}}`, as the other routes answer, in place of `{"error": code, "message",
  "reason"?}`; further fields a code names (`kind`, `parent_id`, `reference_id` and the like) sit
  inside `error`. The `404 not_found` for an `/api/v1` path no route claims answers the same way.
  Codes and HTTP statuses do not change. Announced to Core and the clients first.

## 0.95.6: torrent search reads indexers right; a zero limit matches nothing

- Torrent search: an indexer's title or field decodes once. An escaped entity (`&amp;lt;`)
  read as the character it named, and text inside CDATA was decoded as if it held entities;
  it is now taken as written.
- Torrent search: an indexer that refuses a search with an `<error>` document and HTTP 200 (how
  indexers report a bad API key) is that provider's error in `provider_errors`, with the
  indexer's description. It read as a search that found nothing.
- `GET /api/v1/manage/unmatched/{id}/matches?limit=0` answers no matches, as documented; it
  answered one.
- Tests for the torrent search chain, the acquisition file actions (local and relayed), the
  catalogue's media error answers, probing unmatched files, and the connectivity check.

## 0.95.5: two unlocks of freed memory fixed

Two places locked an object's own mutex, erased the last owner of the object while holding it, and
then unlocked the freed mutex: a write to freed memory, which corrupted the heap. Under load the
suite crashed with SIGSEGV or glibc's `malloc(): unaligned tcache chunk detected`, at times far
from the cause; ThreadSanitizer found both.

- FUSE: reclaiming a quiescent inode (after a removal, from the namespace loop or a lookup).
  A burst of directory removals could crash the node.
- Playback: clearing a session's idempotent creations when the session is deleted.

Each now holds the object by value until its lock is released.

## 0.95.4: Status shows each node's control store; a failed catalogue install backs off

- API: each `nodes[]` entry in `GET /api/v1/status` gains `control_storage` (`available`,
  `capacity_bytes`, `used_bytes`, `free_bytes`): that node's control store against its limit,
  from fresh telemetry (fields 1048 and 1049; a node on an earlier release reports nothing). A
  node within 5% of its limit adds the condition `1 node's control storage is nearly full` and
  makes the cluster `degraded`: a full control store refuses every metadata write on its node,
  and Status said nothing of it.
- A catalogue install that fails (a shard no node present can supply, or a control store too
  full to take one) is no longer tried again for every object the node stores: an import or
  repair raises a storage change for each, and each retry fetched the shards again. A storage
  change now waits out a backoff of 1 s doubling to 5 minutes; a new head or a membership change
  is still tried at once.

## 0.95.3: an import submits each file's catalogue hint once; Status names each node's libraries

A large import submitted every file's catalogue hint twice: once as the file landed, and again
for every file when the last copy finished. Each submission rewrote the whole hint store, so
the second pass held a core for minutes on a job of thousands of files, after the job read
100% and while cancelling it did not stop it.

- A file's hint goes in as the file lands, before the file is recorded complete, so a failed
  submission leaves the file to finish again rather than complete with no hint. The job's end
  submits nothing more.
- A job found cataloguing with no hints in the queue submits them again in one write.
- The genesis administrator's password file, `initial-root-password`, is synced with its
  directory before the node goes on: a crash just after the founding no longer loses the only
  copy of the password.
- API: each `nodes[]` entry in `GET /api/v1/status` gains `dannan_version` and `dagda_version`,
  the libraries that node runs, in full (`0.9.2`), from its telemetry; `null` when it has sent
  none or runs an earlier release. Each node reports them in two new telemetry fields (1046 and
  1047); a node on an earlier release ignores them.

## 0.95.2: repair's memory is bounded by the node's budget

Repair could take a node past its memory: a node of 8 GB was killed for memory twice while
pushing copies to its peer. The store's estimate of the link jumped a thousandfold on a bad
sample (about 20 GiB/s on a 10 MiB/s link), repair's window is five seconds of that estimate,
and a push step read every object it planned before sending any.

- Built on Dagda 0.3.3, which fixes the sample, sends each object as it is read, and bounds the
  window by a number the host sets.
- Macha sets that bound from its memory budget: an eighth of `runtime.retained_memory_bytes`,
  never less than an extent (96 MiB at the default 768 MiB). Resident, that is the window queued
  to send plus about one extent being read.
- `maintenance.max_bandwidth` is not needed for this and stays a limit on the link's rate only.
- The shipped `macha.service` loads the `macha-custody` credential itself, so a node using that name
  needs no drop-in. A missing credential does not stop the unit; Macha refuses to start and says why.

## 0.95.1: a file being written keeps its name through a lagging view

FUSE: a large file copied into the mount of a two-node cluster could commit short,
with no error. A peer's longer metadata branch accepted while this node committed
the file's data left the node's view on the peer's head, which lacked that commit;
the mount took the view's older entry as a replacement of the file, detached the
inode being written, and dropped the rest of its writes. Present since before 0.94.2.

The view no longer gives up this node's own latest commit for a concurrent head; the
fold the new head set wakes brings both. A peer head this node cannot merge is set
aside and no longer holds the view: this node's own head does, though the peer's is
generations ahead. The mount keeps an inode whose last publication a view lacks, and
adopts views only forward while a fold is pending; with none coming it walks the
view whole and logs `fuse_view_behind_adopted`. Writes dropped because their name is
gone are logged with `fuse_writes_retired_unlinked`.

Built on Dagda 0.3.2 (0.3.1 with `Space::covers`; nothing else changes beneath Macha).

## 0.95.0: the store is Dagda's

The store cutover. Macha's object store, its repair, availability survey, retention
claims, garbage collection and their local stages are Dagda's store node, running on
Dannan 0.9.2 beneath Macha; Macha's own store code is gone. Macha keeps its namespace,
metadata, catalogue and the maintenance pass, which drives the store node's steps in
Macha's order and parks until a real deadline: retries, the GC quiet window, a busy
class going quiet, repair's turn and credit on the pass's clock, the store node's local
stages and survey, and the earliest tombstone or garbage batch to mature. Repair ends
its quiet spell when the survey names other work.

A node's disks move to Dagda's layout before its first start: the node is stopped and
`dagda-migrate` converts the store in place, with a before-and-after manifest compare;
`dagda-migrate --reverse` returns it to 0.94.2's layout. Built on Dagda 0.3.1, whose
migration rewrites only each record's header, visits the disk in device order, and
resumes from its own progress file after a crash. Key custody is required: each
node's key and seal root live in `<state>/identity/custody` under a systemd credential
(`custody.credential`, made with `dannan-custody init`); a node without it does not
open its store. `maintenance.collect_garbage` (default false) gates the pass's sweeps:
repair and the survey run regardless, and nothing is reclaimed until it is set.
`maintenance.idle_bandwidth_fraction` now holds repair to that fraction of the link
only while a higher class is present, here or at a peer; with none, repair uses the
whole link, bounded by `max_bandwidth`.

The API is 0.94.2's: Status keys, codes and messages are unchanged, Dagda's own message
types counted under the 0.94.2 types whose work they took over.

A durable write now syncs each directory it makes into its parent, so a crash after it
returns cannot lose a new directory and the file in it.

## 0.94.2: the availability survey asks again after any failure

Availability: a survey read a peer whose telemetry had not yet arrived as one too
old to answer, failed its diff without asking, and asked it again only when the
membership changed. A survey that ran first after a start or a restart left
everything only that peer held `unknown` until the next topology change. Every
peer is now asked, and a diff that fails is asked again on the survey's backoff
(1 s, doubling to 5 minutes). Test ports stay below Linux's ephemeral range.

Build: a tree configured with no build type now builds RelWithDebInfo (-O2 with
symbols), the configuration CI gates. The deploy trees had none, so 0.94.1 and every
release before it ran Macha's own code unoptimised; 0.94.2 is the first deployed
optimised build, and CPU and latency figures move with it.

## 0.94.1: an async playback start lets go of its candidate

Playback: an async start owned the session it was building and that session owned
the start back, so every async transcode start kept its candidate session, with its
plan, probe, source lease and subtitle cache, for the life of the process. The start
now lets go of the candidate when its worker finishes; the live session keeps its
start for status. Found by the new CI gate's LeakSanitizer run.

The repository gains its CI: GitHub Actions builds on Debian trixie against Dannan
0.5.3, runs every test binary, clang-tidy 19 with warnings as errors, the ASan and
UBSan suites and coverage (`tools/ci.sh` runs the same gate locally or on a host
over SSH), with CodeQL beside it. The tree is formatted with clang-format 19 and
clang-tidy reports nothing; neither changes behaviour. `strerror` gives way to a
thread-safe `errno_text`.

## 0.94.0: the cluster transport is Dannan's

The transport cutover. Every node runs Dannan 0.5.3's node beneath Macha: its
transport, roster, telemetry, public connectivity and inbound answer, with Macha's
message types on its routes (Macha's types numbered from 512). Nodes before 0.94.0 and
nodes on 0.94.0 or later cannot talk to each other, so every node changes together. Before the first
start, `dannan-import-macha <state>` converts the roster, the inbound answer and the
last-known telemetry, keeping each original as `<name>.macha`; restoring those and
reinstalling 0.93.6 is the rollback. A node hosts extents while it carries the
`dagda/extents` advert. Each cluster call names its deadline: control 2 min,
metadata 5 min, object transfer 30 min, presence probe 2 min. The transport and Macha
share one retained-memory budget, the node's. Dannan's journal lines go through
Macha's log, each led by its scope.

## 0.93.6: repair comes back after yielding to a viewer

Repair: a step that yielded to a viewer or loader set no wake for the next one. The
busy wake and the share's next turn both read whether a higher class was active when
the pass began, so a viewer arriving during the step left neither set, and once the
credit passed an extent the credit deadline was not set either: maintenance slept
until an unrelated event, for 31 hours on both nodes at `idle_bandwidth_fraction` 0.5.
A yielded step now looks again after an interval, where the share paces it.

## 0.93.5: a damaged history frame loses only that frame

Metadata history: a frame's length word is outside the AEAD, and damage to it read as
a torn tail, so opening a node cut every later frame from `history.log`, and a length
over 2 GiB refused the file and sent the node to seed recovery. A frame that does not
authenticate now means looking for the next one that does: everything from there on
stays, and the damaged bytes stay in the file until history is next truncated. Only
when nothing later authenticates is the rest cut, as a torn tail always was. A read
that fails cuts nothing: what was not read is read at the next open.

## 0.93.4: one file's error stays that file's, and repair walks a new list

Repair: a pull list arriving after an empty one, or after the last list was
finished while the push still ran, was passed over and the pass reported settled,
so repair parked until something else woke it. The step that first sees a list
now walks it. A disk coming back now wakes maintenance, so the survey and repair see it with
nothing else happening.

Import: an error belonging to one file (`destination_conflict`,
`destination_parent_not_directory`, `partial_not_file`, `size_mismatch`) fails that
file alone, and the job goes on. The file's state is `failed`, with `error_code` and
`error`, and the job carries `files_failed`; a job with failed files ends `completed`.
A destination appearing during the copy is `destination_conflict` too. A failed file
stays failed: `pause` and `resume` of it are refused, `cancel` leaves it out. To try
again, submit its source path. Per-file actions now work on a `failed` job.

A file that probes as a film, in an extras folder under a title that has episodes,
is filed under that series, keeping its folders below the title, and is not sent to
the catalogue. Files already in the namespace stay where they are.

Storage: a read failing on the device keeps the object, warns and counts in
`storage.read_failures`, in a reader and in the scrub; only a record that reads and
does not open is removed. A node with disks configured and none online reports
`startup.data_storage_degraded` in Status and warns at startup.

Maintenance: a stop during the survey's diff ends the survey and no longer counts
as failed peers; `not_held` pauses over the ids beside its view; the inventory walk
checks the stop. Two deletes of one object each hold its mark. The predicate queries,
which nothing called, are gone.

## 0.93.3: genesis and the inline formats are gone

Genesis is a fixed constant holding no tree, and a founder builds the root
directory itself; a node still at genesis reads an empty root directory. The snapshot readers SM5 to SM13, SM15 and SM18 and the delta
readers DLT1 to DLT4 are gone, with the map encoders; a record is SM14, SM16,
SM17 or SM19 and a delta DLT5 to DLT11, byte for byte as before. Reconciliation
refuses a head with no tree. Mutations retire objects only into tombstone
batches, and maintenance no longer stamps, erases or moves inline tombstones.
The `tombstones` maintenance trace line loses `stamp=`.

## 0.93.2: legacy authority is gone

A record with no write floor is accepted only as genesis on a founder; any other
checkpoint without a certificate goes to peer recovery, as one with a floor
always has. A policy commit changes only the data replication. The
`current.meta`/`committed.meta` layout and `mutation-sequence.meta` are no longer
read.

## 0.93.1: the legacy write API is gone

`MetadataReplica`'s `cas`, `cas_delta`, `install_committed_delta`, `seed`,
`remember_committed` and `remember_current_committed` refused every state with
a write floor, and no caller remained. A commit is stored and accepted. Nothing
in the replica writes its journal now; what it reads from one is unchanged.

## 0.93.0: a namespace is a tree from its first commit

A new namespace is founded on the content-addressed Merkle tree: the
founding record carries the root and no entry map. It was founded inline,
with every file and extent in the record, and stayed inline until re-rooted
by hand, so the record grew with the library. On a 1.6 TB library it was
21 MB, and every head materialisation, replayed delta and checkpoint
rewrote it: a node spent a core re-encoding it, imports slowed to under
1 MiB/s, and stop and reload waited behind the replay.

Accepting a head the replica already holds, under a certificate that adds
nothing, is now a lookup rather than a materialisation of the head and its
parents; parents are materialised only for a record without a write floor,
whose policy check reads them.

Every metadata mutation is an exact delta applied to the tree; the
whole-snapshot mutation is gone, and so is `macha-namespace-migrate`, which
re-rooted an inline namespace by hand.

The availability path table followed the tree while what was out of reach
changed, so a file whose only copy went out of reach kept reporting itself
complete; it follows the tree now only when that answer is unchanged.

## 0.92.5: a stale tombstone in a batch is erased

A tree-backed head keeps its tombstones in batches, immutable control
objects the head names. A tombstone made stale by its content being written
again was erased only from the inline list, which a tree-backed head does
not use, so in a batch it stayed: every maintenance pass committed another
mutation that changed nothing but its clock, and the generation churn kept
the CONTROL and DATA collectors shut. The two nodes' recent histories held
nothing else, about 20 commits a minute. The batch holding a
stale tombstone is now dropped and the rest of it written again at its own
retirement time, and a batch the erase has dropped is not dropped again as
matured.

## 0.92.4: the stop that hung, and the second loop's defects

A stop issued during the availability survey's walk of the namespace hung
for the systemd timeout and was killed: the walk, a trie lookup per extent
over the whole library, checked nothing between objects, and the stop joined
it. The survey's walks now take a pause that ends them when the pass is
asked to stop, caught by the pass, which then ends.

0.92.3's claim guard was held across a DATA unlink, so a claim arriving in a
metadata commit, which is control work, could wait on the DATA device. A
delete now holds the guard only to check that no claim stands and to mark
the object as being deleted, and unlinks under the mark alone; a claim that
arrives meanwhile finds the mark and treats the object as not present.

The Dannan session's reading of Macha for its port found more. Status
reported the RPC connection counts as literal zeros and the canonical count
as the peer count less one; the transport's own counts are reported. The
remote metadata generation was loaded, raised and stored, so two readers
could put an older value back; it is raised by compare-and-swap. A dial was
counted as a connection before the peer's identity was checked. The torrent
disk workers and publisher and the playback start and replacement threads
ran unsupervised, so an exception escaping one ended the process; they run
under the supervisor, a disk job's failure is logged and the worker goes
on, and the source guard that enforces this now sees every thread
construction. A test asserted on another thread, which would have ended
the process rather than failed the case. Two held-ledger tests still waited
on the seed marker rather than the store's answer. The telemetry gossip
comment, the write-floor comment and the ledger cache comment said what the
code does not.

A maintenance trace case failed intermittently. A commit that lands ahead of
the survey makes repair's push leave its list and return to it, and each
change owes a further pass an interval later, as designed; the fixture's
clock stopped short of them, so repair ran on into the next step and walked
a claim that step had just lost. A step now moves past every follow-up the
pass owes.

The README lists the Samsung Tizen TV client.

## 0.92.3: defects the Dagda port found, fixed here first

Dagda moved Macha's store and read it closely. What it found is fixed in
Macha, so the libraries match Macha's corrected behaviour, never its old one.

A local store's accounting scan could deadlock a write: a put or remove took
the object's lock and then waited for the scan, while the scan takes each
object's lock as it walks, so a write to an object the scan had not reached
yet waited for ever once it did. The wait now comes before the object lock.
The scan also started before the held ledger existed, so its records of
loose objects could be read and written on two threads at once; the ledger is
built first. A scan's completion or failure was flagged and signalled without
the waiters' mutex, so a waiter could check, miss the flag, and sleep through
the wake; the flags are set under the mutex, and a stop wakes the wait through
its own token. The held ledger marked itself seeded before installing the
changes queued during its seed, so `has()` could deny an object a put had
just returned for, and a crash between the marker and the install lost those
changes on restart; the install comes first, under the flush lock, then the
marker.

A claim could land between a delete's check that none stood and the delete
itself, in the garbage sweeps, a cluster-wide erase and a peer's delete
request; the object was then claimed and gone until the claim walk restored
it. A striped claim guard is held across each check and its delete, and
across each presence check and the claim it justifies.

Repair told a refilled pull or push list from the one before by its buffer
address, which a vector refilled in place keeps, so a changed list could look
unchanged, a pass report complete, and repair fall quiet until the next event.
The maintenance pass numbers each refill and repair compares the numbers.

A torrent request's removal stamped by a node whose clock was ahead expired
at once, the unsigned difference having wrapped, so a branch that had not
seen the removal could bring the request back; a removal from the future is
fresh. A delta could carry a torrent request with no id, which the snapshot
decoder refuses, so a head that applied it wrote a snapshot it could not read
back; the delta decoder refuses it too.

## 0.92.2: book credits, titles, series and dates read properly

The first real library showed what a Kindle file's record really holds. An
author stored surname first (`Pembrooke, Tessa`) is now the same author as
`Tessa Pembrooke`; a comma list of full names is split at every comma, not
only the first; `Unknown` is no author. A title that only repeats the file's
internal database name (`PembInkr`) is no title, so the folders and file name
give it. Book text keeps its punctuation: `J.R.R. Thornbury`, `Moth-Girl` and
the dash in a subtitle are no longer taken for file name separators.

Store clutter comes off a file's title and names the series, the only series
information a MOBI has: `Rising Smoke: (Fenmoor novel 40) (Fenmoor
Novels)` is Rising Smoke in Fenmoor at 40, and `Little Saints: Fenmoor
Novel, A` is Little Saints in Fenmoor. An Open Library edition's series is used
when the file gives none and the entry says it is a series. `published` is a
plain date when the file holds a timestamp, the nearest day to it, since tools
write a local midnight in UTC.

`.azw` and `.prc` files are catalogued as books, served as
`application/x-mobipocket-ebook`, read for metadata and converted, from one
definition of a Kindle file. The book rules move to version 3, so the scanner
reads its books again and replaces them with no operator action; their ids
may change, their media ids do not.

## 0.92.1: books read from their own files, and MOBI converted to EPUB

The first library catalogued under 0.92.0 came out wrong: MOBI files laid
out as `Title/Author/Title - Author.mobi` with a `cover.jpg` beside each were
catalogued with title and author swapped, no ISBN and no cover. 0.92.0 read
metadata from EPUB files only, never looked beside a book, assumed
`Author/Title` folders, and catalogued a book from its first reading of the
path as soon as Open Library did not know it, so the other reading was never
tried.

A MOBI or AZW3 header is now read like an EPUB package: title, authors,
ISBN, publisher, date, description, language and the embedded cover, with
only the header and the cover image fetched. Calibre's `metadata.opf` beside
a book fills what the file lacks, the series most often, and a cover image
beside it (`cover.jpg`, `folder.jpg`, or one named after the book) is used
when the file has none. A file name `Title - Author` whose two halves are
both folders above it is read that way round, whatever the folder order,
and Calibre's `(id)` is not part of a title. Open Library is tried with both
readings of a path before the file's own reading stands.

Each scanner book records the version of these rules; a scanner book made
under older rules is read again from its file and replaced, with any author
or series only it named. A book edited by hand is left alone. The books
already catalogued are corrected this way with no operator action.

A MOBI or AZW3 book can be converted to EPUB on request:
`PUT /api/v1/catalogue/media/{id}/conversions/epub` starts a conversion with
libmobi's `mobitool` (Debian: `libmobi-tools`), run as a low-priority child
process so a book that breaks the parser fails only itself, and
`.../content` serves the result with ranges. An encrypted (DRM) book is
refused with `encrypted`. Converted copies are kept on the node within a
cache limit.

Book support is switchable like BitTorrent: `-DMACHA_ENABLE_BOOKS=OFF` builds
without it, and `books.enabled` (default off) turns it on per node, scanning
and conversion together; `books.conversion.enabled` adds conversion. A node
without book support still reads catalogues holding books and serves their
files. The `books` scan provider now follows `books.enabled`.

## 0.92.0: books

Ebooks are a media class beside films, TV and music. The catalogue gains
`book`, `author` and `series`: none has a parent, and a book names its
authors and its series by reference, since it may have several of each
(two authors; a series that changes author; a book in a main series and a
sub-series). A book carries `author_ids`, `series` (with each position,
fractional for a novella), `language`, `publisher` and `published`; its
files are its formats, so an EPUB and a PDF of one edition are one item.
An author or series left referenced by no book goes with its last book,
as an album does, and shows a book's cover when it has none of its own.

The `books` scan provider (off until enabled, roots `/Books`) catalogues
EPUB, PDF, MOBI, AZW3, FB2 and CBZ files. An EPUB's own record is read
first (title, creators and their roles, ISBN, language, publisher, date,
description, series, cover) through a reader of Macha's own that fetches
only the archive's directory, the package and the cover; then the path
(`Author/Title (Year)/file`, `Author/Series/NN Title/file`,
`Series/NN Title/file`, `Author - Title.epub`). Open Library is asked by
ISBN, then by title and author, at most once a second; a title alone
never matches, and a book the provider does not know is catalogued from
the file. Ingest files a book under `/Books/<first author>/<title>/`.

`GET /api/v1/catalogue/media/{id}/content` serves any stored file as it is,
with HTTP ranges and `download=1` for an attachment: a book is read through
it, never through a playback session, and its profile route answers
`422 profile_not_applicable`. Listing and search take `author=` and
`series=`; the metadata editor takes `kind=book` searches,
`openlibrary:edition:<olid>` and `openlibrary:work:<olid>` references, and
manual books. Catalogue shards are written as MCAT0023; 0021 and 0022
shards are still read. A node on an older release cannot load a catalogue
holding a book, so every node is upgraded before the provider is enabled.

## 0.91.6: a namespace is a tree from its first commit (unreleased)

- Work-in-progress number on the branch that became 0.93.0: a new namespace is founded on the Merkle tree, every metadata mutation is an exact delta onto the tree, and `macha-namespace-migrate` is removed.
- Never tagged; the branch was merged into develop as 0.93.0 (`076115f`). See 0.93.0.

## 0.91.5: an import waits for its disk

An ingest job whose bytes no node present can take, because the DATA disk
is offline, stalled or full, is `blocked` with `storage_unavailable` and
retried every `ingest.blocked_retry_ms`, keeping what it has copied. It
was `failed` with `import_failed` ("object replication quorum
unavailable"), so a disk that dropped out for a minute ended a long import.
The store reports the condition as `StorageUnavailable`, and the
filesystem's write path as `FsStorageUnavailable`, still `EIO` to FUSE.

## 0.91.4: the shipped example configuration loads

`macha.yaml.example`, installed as the first `macha.yaml`, set
`catalogue.api.control_workers: 2` beside
`session.max_concurrent_password_checks: 2`, which the loader refuses, so a
fresh install could not start. The example now uses the default of 4, and its
test fails on any load error rather than only on unknown keys. The example
also gains `runtime.reassembly_memory_reserve_bytes` and the streaming start
and per-account transcode keys, names `initial-root-password` and the
`view_status` role correctly, and uses one key path throughout.

The documentation was checked against the code and corrected: install steps
(creating the cluster key, an empty `state_path`, a DATA backend as an empty
subdirectory, the immutable mountpoint), metadata acceptance and retention
claims (a commit is accepted on the committing node alone), the protocol
version (23), the playback request (`preferences.mode` is required), API
error codes and fields, and new Sessions and Cache warming sections in the
configuration reference. `systemd/macha.conf.example`, never installed, is
removed.

## 0.91.3: every admitted request is answered

A burst of replies larger than a connection's outbound queue (256
messages) no longer loses the excess. A caller may await 512 replies on
one connection, so a burst released together overflowed the queue: the
reply was refused, its fallback error was refused too, and the caller
waited for its no-progress deadline, or for ever without one. A reply the
queue or the retained-memory budget cannot take is now replaced by
`error_reply(503, "transport_busy")`, a try-later answer, which may pass
the queue's message limit by one per awaitable reply; past that the
connection is closed, which answers every call on it. A reply refused on a
dialled connection no longer closes that connection.

## 0.91.2: one file of an import at a time

A file in an ingest job can be paused, resumed or cancelled on its own:
`POST /api/v1/ingest/jobs/{id}/files/{index}/{pause|resume|cancel}`,
answered from any node and relayed to the owner as the job's own actions
are. A paused file stops at its next checkpoint, keeps its partial, and the
job goes on with the rest; when only paused files are left the job is
`paused`, and resuming one of them resumes it. Resuming the job resumes its
paused files. A cancelled file is never imported, loses its partial, keeps
its source, and leaves the job's `files_total` and `bytes_total`. Each
`files` entry now carries its `index` and a `state` (`queued`, `importing`,
`paused`, `completed`, `skipped`, `cancelled`).

## 0.91.1: an ingest job runs on the node it names

`POST /api/v1/ingest/jobs` takes an optional `node_id`: the node that runs
the job and reads `path` on its own filesystem, checked against its own
`ingest.source_roots`. Absent or null is the node that received the
request, as before. The node that receives it passes the job on over a new
node-to-node message (`submit_ingest_job`, 51; reply 127). The `202` names
the running node in `node_id`. A node that is not an active member is
`409 placement_failed` `node_not_member`, one before 0.91.1 is
`409 placement_failed` `node_not_ingest_capable`, one that cannot be asked
is `503 node_unreachable`, and the running node's own refusal is the `400
bad_request` it gives locally. Listing, inspecting and acting on ingest
jobs already worked from any node.

## 0.91.0: a single node, complete

No code changes from 0.90.96: this release names the state the cluster is
in. Development pauses here until a second node is back.

Since 0.90.17 the node has been reworked around four rules: absent nodes
never block (any node may vanish forever; writes, deletes, merges and
collection proceed with what is present); local is always fast (every
read and write goes through one journalled mechanism and never waits on a
peer or walks the namespace); pace, never gate (no subsystem waits for a
higher class to go idle); and three answers (every request is "here it
is", "cannot, and that will not change", or "cannot say now" with a
bounded backoff). What a node holds is one identity, its held tries' root,
and what the cluster holds is found by diffing those tries, never by
walking the namespace.

The cluster is one node, node-f, since 2026-10-13: 1,011,452 referenced
extents, 353,662 held, the rest on nodes out of reach and reported so.
Alone it serves, ingests, scans, writes and surveys; a reboot brings it
back by itself. What one node cannot show is the half of the design that
needs a peer: repair by diff (built, measured on two nodes through
0.90.76), metadata reconciliation and rejoin. Those wait for the second
node.

Open, for when it returns: the repair half of the replication-by-diff
proposal's stage 5 (the store walk, push cursor and presence probes are
still there as repair's fallback), whether a configured disk that is not
yet online should read `unknown` rather than `unavailable`, and the items
in `TODO/ACTIVE.md`.

## 0.90.96: the availability survey is by trie diff only

No API or config changes. On the wire, `tree_holdings` (message 48) is
retired: a node answers it 501 `not_implemented`, and never sends it.
On disk, nothing changes.

The survey no longer rolls this node's holdings up the namespace tree or
asks peers about tree nodes. What this node lacks is the inventory's
referenced set (namespace and catalogue together) read against its held
trie in id order; each peer's held trie is diffed against this node's.
A peer that cannot finish its diff no longer puts the survey back on the
tree: what only it might hold reads `unknown`, the last survey's
`unavailable` stands, and the peer is asked again after a backoff. A peer
older than 0.90.72, which cannot answer a diff, is `unknown` until it is
upgraded. The roll-up, the tree survey and its memo, the tree questions'
codec and the inventory's separate list of catalogue objects are gone;
repair pulls from the joined list, which covers the catalogue's objects as
it does the namespace's.

In the maintenance pass the survey now runs after the inventory stage,
which it reads, and before repair, which reads its lists; it ran before the
inventory, and would have seen each rebuild one pass late.

The survey's debug line now reads `referenced=` (the inventory's DATA set)
and `prefixes_asked=` where it read `extents=` and `tree_nodes_asked=`, and
`method=` is `diff`, or `gained` for a survey after a gain alone, which
asks no peer.

Tests: the diff survey with a peer failing mid-diff leaves what the other
does not hold unknown and keeps the other's lacks; what this node lacks is
the referenced set, a trie and a list beside it, less every disk's
holdings, for none to three disks.

## 0.90.95: a node with several disks is surveyed by trie diff

No API, config or on-disk changes. On the wire, a node with several DATA
disks now answers a `trie_diff` root question where it answered 501
`several_held_tries`; nothing else changes.

A node's held trie is now the union of its online disks' held tries, read
as one trie whose summaries are those one trie over the same ids would
have. The availability survey and peers' diffs use it, so a node with
several disks is surveyed by diff like a node with one, and the node's
holdings identity is that union's root: any two nodes holding the same ids
share it, whatever their disks. Nothing is stored or journalled for the
union. Only subtrees several disks hold differently are worked out, and
each union reuses the last one's subtrees where the disks are unchanged.
A one-disk node's union is its disk's trie, at no cost.

This clears the way for the replication-by-diff proposal's stage 5, which
retires the namespace-tree survey, without dropping nodes with several
disks.

Tests: a union of one to three tries, records split and shared among them,
reads as one trie of the same records below every prefix and diffs against
it as equal; one made from the last after puts and removals reads as one
made afresh; a pool holding ids across two disks has the same identity as
a pool holding them on one; the diff survey finds the same answer with
this node and a peer each on two disks.

## 0.90.94: what only an unreachable node holds is unavailable

No API, wire, config or on-disk changes. The availability values are the
same; a file whose only holder is out of reach now reads `unavailable`
where it read `complete`.

The availability survey kept its last answer while every other hosting
node was out of reach, so a file only the absent node held still read
`complete` and its title showed as playable. On 2026-10-13 node-c dropped
out at 11:28Z and node-f showed its titles as playable from then on. A node
with no host in reach now surveys alone: what it lacks is held by no
reachable node, as `unavailable` already says. When a host comes back, the
change in peers asks it again.

Two more fixes in the same survey:

- One definition of unavailable. The first survey after a start ran before
  the first inventory was built and fell back to the namespace tree, which
  leaves out the catalogue's objects: 200,930 unavailable against the
  diff's 201,372, held until something else changed. The survey now waits
  for the inventory (looking again every 5 s).
- A survey some peer could not finish (a peer restarting) replaced the last
  set: `unavailable=0 unknown=671994` on node-f, so repair's pull asked about
  lost extents again. What was last unavailable now stays so, less what
  this node has gained, and the survey is asked again with backoff, a
  failed trie diff included.

Tests: with the only holder out of reach a file reads `unavailable`, and
`complete` once the holder is back (the old code kept `complete`); a survey
a peer could not finish keeps the last unavailable set less what is now
held.

## 0.90.93: the torrent backend notices a disk mounted after start

No API, wire, config or on-disk changes.

The torrent backend decided once, as it started, whether its staging
shares a DATA disk, and reported its I/O to that disk's pressure monitor
only if so. On node-f after the power cut of 2026-10-12 it decided before
the USB disk was mounted, though staging and DATA both live on it, so the
monitor never heard the torrent's writes that run. The question is now
asked again every 30 s, and the answer logged when it changes.

## 0.90.92: the pull has its own share of a repair step

No API, wire, config or on-disk changes.

Push and pull counted the objects they examined against one budget per
repair step, and the push ran first. A push pass that settled a full
window every step held the pull back until the pass ended: after an
unclean stop on 2026-10-12, node-f's push examined 57,082 of its 357,000
objects in 29 minutes, sending nothing (node-c held them all), and its
pull examined none. Each now has its own count; the step's operation and
byte budgets are still shared.

Test: a push with 100 objects to settle and one object to pull fetches
it in the first step (on the old code the pull examined nothing).

## 0.90.91: a busy peer still says what it does not hold

No API, config or on-disk changes; the presence reply's meaning is
unchanged.

0.90.89 made a peer whose DATA admission was busy answer "cannot say" for
every object of a presence batch from the first one it could not admit.
A pushing node sends nothing to a peer that cannot say, so node-c's push
to node-f stopped while node-f was busy: about 67 MB a minute until 17:40:21Z
on 2026-10-12, when a build started on node-f, and nothing after. Absence
needs no read: an object the index does not list, with every disk
online, is answered "not held" without admission. Only a held copy, which
must be read back to count, waits for admission.

Test: with the peer's background admission full, an object it lacks is
"not held" and one it holds "cannot say", then "held" once admission
frees (0.90.89 answered "cannot say" for both).

## 0.90.90: "loopback only" judged once the listen sockets settle; FUSE counts before it wakes

No API, wire, config or on-disk changes.

The torrent session warned that it had bound no routable interface
whenever the first batch of libtorrent's alerts held only the loopback
socket, though every routable address bound in the same second (node-f,
2026-10-12 15:35:30Z). The warning is now decided 10 s after the first
listen report, and the worker wakes to decide it even with nothing else
to do.

The FUSE durability loop woke a closing writer before it counted the
batch in `durability_batches` and `durability_writes`, so a status read
straight after `release()` could miss the writer's own writes (node-f's
gate, 2026-10-12, one failure in a full run, none in 20 alone). The batch
is counted once its journal fsync returns, before the wake; durability
and its timing are unchanged.

## 0.90.89: a push waits for a peer that cannot say

Wire change, compatible both ways; no API, config or on-disk changes.

- Repair's presence round answers each object three ways: held intact,
  not held, or cannot say now (one of the peer's disks is offline, or its
  DATA admission is busy from that object on). A busy peer answers the
  rest of the batch "cannot say" instead of refusing all of it. An older
  node reads "cannot say" as held, so it sends nothing.
- A peer that cannot say, by that answer, a refused or failed request, or
  a timeout, was taken to lack every copy asked about and was sent each in
  full (up to 4 MB an object over node-f's 1.3 MB/s link). It is now neither
  a keeper nor sent a copy: the object is taken up again after a delay
  doubling from 1 s to 10 minutes, at once when membership or this node's
  disks change, and the pass moves on. Pull and push share the one retry
  rule.

Test: a peer that answers "cannot say" for every object, and one that
refuses the batch as busy, are sent nothing; once each says it lacks the
copies, all four are pushed.

## 0.90.88: a refusal says whether asking again may help

Wire change, compatible both ways; no API, config or on-disk changes.

- Every RPC refusal carries an HTTP status number and a snake_case code
  beside its English reason, as the HTTP API's errors do: `404 not_found`,
  `429 try_later`, `503` for "not now" (`storage_busy`, `stopping`,
  `storage_unavailable`, `holdings_seeding`), `501 not_implemented` for a
  message nobody answers here, `500 internal_error` for a handler that
  threw, and so on. The reason stays first in the payload, so an older
  node still reads it; a refusal from an older node names no status and is
  taken as "may change".
- A peer asked for an object it does not hold answers `404 not_found`
  only when every one of its disks is online; with one offline it answers
  `503 storage_unavailable`, since the copy may be there.
- A fetch from peers comes to one of three answers: the object;
  `not_found`, every online peer that might hold it said it does not; or
  `try_later`, nothing settled it now (a peer busy, stopping, unreachable
  or with a disk offline, no peer online, or the fetch abandoned).
- Repair counts an object as unsourceable only on `not_found`. On
  `try_later` it asks again after a delay doubling from 1 s to 10 minutes,
  and at once when membership or this node's disks change. It pulls
  nothing while no disk of its own is online. On 2026-10-12 node-f counted
  352 unsourceable objects in its first minute after a power cut (the USB
  disk spinning up, the survey not yet run), one more at its next
  shutdown, and 55 while node-c restarted; every one was an extent nobody
  holds or a peer that could not answer, and none was new loss.
- The cluster job view knew a peer without the torrent plugin by matching
  the text "torrents not available", which the refusal never said; it
  reads `not_implemented` now.
- Repair's presence round asks a peer id by id only when the peer does not
  know the batched question, not when it is busy.

Test: a lone node's pull of an object nobody holds counts nothing; when a
peer that does not hold it joins, the object is asked again at once and
counted (on the old code the lone node counted it with no peer to ask).

## 0.90.87: the unmatched list is the cluster's; the acquisition audit's API changes

API and wire changes, announced to Core and every client before release.

- `GET /api/v1/manage/unmatched` lists every node's unmatched files. A
  scan's records stay on the node that scanned, so each node listed only
  what arrived while it coordinated scanning (674 on node-f, 614 on node-c,
  748 in all, 2026-10-12). Each node now polls its peers' records every
  30 s with the new `get_unmatched_hints` message (sent only to peers on
  this release or later, and answered "unchanged" when nothing moved), and
  the list joins them with its own, never waiting on a peer. A file bound to
  a movie, episode or track on any node is not listed. Any node acts on any
  listed id: the actions need only the file's path and media id. Test: node
  2, with no records of its own, lists node 1's two files, matches one and
  deletes the other, and both leave both nodes' lists (on the old code node
  2 listed none).
- One `catalogue.state` rule for an ingest job and its torrent job.
- `GET /api/v1/ingest/jobs/{id}` for another node's job asks the owner;
  `catalogue.items` is null when the owner cannot be asked.
- `GET /api/v1/torrents/search` returns results in provider order, not
  sorted by seeders.

## 0.90.86: a release's cover listing is fetched once

No API, wire, config or on-disk changes.

The metadata editor's cover options for a MusicBrainz release fetched the
release's Cover Art Archive listing, then matching a file to that release
fetched the same listing again to choose its cover (on node-c, 2026-10-06,
the first track's lookup took 1.4 s of its 4.1 s, and each listing fetch
1.5 to 2.1 s). Both now read one cached
listing; a listing that fails to load is no longer remembered as "no cover",
so the next track asks again. Test: the editor offers a release's covers
and two of its tracks are matched with one Cover Art Archive request (two
on the old code).

## 0.90.85: a reverse dial logs without holding the client

No API, wire, config or on-disk changes.

A dial request to an inbound-incapable peer logged its `dial request sent`
and `dial request answered` DEBUG lines while holding the RPC client's lock,
so a slow log sink held every caller placing a call. Both lines are now
written with the lock released. The client's lock is documented as taken
before the node's membership lock, which its local-node callback takes.

## 0.90.84: a pause or cancel stands over a failing ingest

No API, wire, config or on-disk changes.

From the acquisition API audit: a pause accepted while an ingest's worker
was busy was overwritten when the worker then failed (`pause` had answered
yes; the job read `failed`), and a job that blocked overwrote a pause or a
cancel the same way. A failure and a block now go through the rule progress
already used: a pause or cancel accepted since the worker last looked stands,
with the failure logged on the node. Test: an ingest paused, or cancelled,
while its worker is inside a commit that then fails keeps the answer given,
with no error; the paused one resumes and completes (on the old code the
pause read `failed`).

## 0.90.83: an ingest stopped mid-put resumes; a merge names its conflicts

No API, wire, config or on-disk changes.

A node stopping cancelled its filesystem I/O before it told the ingest to
stop, so a put cut off in between failed the job (`write cancelled`, or
`object replication quorum unavailable` before 0.88.0) while the ingest still
counted itself running: the job was saved as failed and stayed failed after
the restart. The stop now asks every service to stop first and cancels the
filesystem's I/O last, so the ingest sees its own stop and the job resumes.
Test: a node stopped while an ingest copies a 96 MB file (each stop step
held 100 ms) restarts with the job resumed, and the file arrives byte-exact
(on the old order the job was failed).

A merge that records a conflict now logs each one's key at WARN (up to 16
per merge, then a count), beside the existing count in `metadata histories
reconciled`, so a conflict can be traced from the journal alone.

## 0.90.82: a failed convergence run retries once things settle

Config: `maintenance.convergence_settle_ms` (default 1000) and
`maintenance.convergence_max_delay_ms` (default 10000). No API, wire or
on-disk changes.

After a failed metadata convergence run, its retry backed off (30 s doubling
to `no_progress_backoff_ms`, 300 s on the cluster), and a peer rejoining or
a new head found the run already scheduled and did not end the wait; only an
unrelated wake brought it forward, and then every such wake retried at once,
so while events streamed the backoff bounded nothing. Each of these events is
now a retry trigger: the retry runs `convergence_settle_ms` after the last,
so a burst is one run, and no later than `convergence_max_delay_ms` after
the first. A run that has not failed runs on its first event as before. Test:
with a peer committing every 200 ms for 5 s while runs fail, one run fails
and the retry runs once the commits stop (the old pass retried three times).

## 0.90.81: staging availability reads true across nodes

No API, wire or on-disk changes beyond 0.90.80's.

Checked on the cluster after 0.90.80: each node reported its own staging
`available: true`, but its view of the other said `false` (the polled
staging object was parsed without the new field), and
`GET /api/v1/ingest/status` built its staging object without `available`.
Both fixed; a node that does not report the field (before 0.90.80) made its
staging directory on demand and counts as available. Test: node 2 reads node
1's staging as available.

## 0.90.80: nothing is staged without its staging directory

API: the staging object (`GET /api/v1/ingest/status`, `GET /api/v1/torrents/nodes`)
gains `available`; `not_accepting_reason`, a torrent job's `error_code` and
an ingest job's blocked `error_code` gain `staging_unavailable`; a placement
can fail with reason `staging_unavailable`. No wire or on-disk changes.

On 2026-09-24, with node-f's disk absent, torrent and ingest staging wrote to
the SD card under the empty mount point: Macha created `ingest.staging_path`
whenever it was missing. It now creates it only when it lies inside
`state_path` (the default, `<state_path>/tmp/ingest`); one configured
elsewhere is created once by the operator, on the disk meant to hold it.
While it is missing nothing is staged: a torrent add is refused
(`staging_unavailable`), running downloads are held and blocked, restored
ones are added held, an ingest of a staged source blocks, and each resumes
by itself when the directory exists again. Both nodes' staging directories
exist on their disks. Tests: staging is available only while its directory
exists; an ingest whose staging directory goes blocks as
`staging_unavailable`, recreates nothing, and completes once it is back.

## 0.90.79: an ingest re-bases when a merge rolls its partial back

No API, wire or on-disk changes.

On 2026-09-23 three torrent-sourced ingests on node-e died with `concurrent
file content change`: a reconciliation merge had rolled each partial back
to an earlier checkpoint of its own writes, and the copy's next checkpoint
commit found its basis stale and failed the job. A stale basis now throws
`FsStaleBasis`, still `EAGAIN` to every caller that reads only the code, and
the ingest catches it: it reopens the partial, continues from the smaller of
its size and what the copy had written (a partial is the job's alone, so
what it holds is a prefix of the copy), seeks the source there and logs
`ingest re-based`. Three re-bases with no commit between them fail the job
as before. The merge rule and the reconciler (the incident's other two
parts) are unchanged. Test: an ingest whose partial is rolled back to empty
while a checkpoint is held completes byte for byte; refusing to re-base
fails it exactly as the incident did.

Also: `namespace_migration/test_tombstones_live_in_batches_in_a_tree_backed_head`
failed about half its runs (on 0.90.70 too). With a 4 s grace the migrated
head's one tombstone had often matured by the time the tombstone gate first
opened, so maintenance collected it, correctly, instead of moving it into a
batch, and the test waited for a batch that never came. Its grace is now
20 s, longer than the first passes take; 12 of 12 runs pass.

## 0.90.78: a missing local replica is not ready, not a failure

No API, wire or on-disk changes.

`FileSystem::local_snapshot()` and `local_snapshot_view()` threw a bare
`runtime_error` ("local metadata replica unavailable") when this node had no
local metadata record yet. An ingest failed on it (`import_failed`) instead
of blocking as `metadata_unavailable` and retrying, and the FUSE frontend's
startup wait, written to wait out `MetadataNotReady` within
`initial_namespace_timeout`, never caught it, so the mount's construction
failed into supervisor backoff. Both now throw `MetadataNotReady`. No test:
a started node creates its local record before anything can ask, even with
its peer unreachable, so the state is reached only through damaged metadata.

## 0.90.77: catalogue objects nobody holds are unavailable

No API, wire or on-disk changes.

Replication by diff, stage 4, first part. The survey by trie diff now
checks the catalogue's DATA (artwork, media indexes: the inventory's
objects outside the namespace) beside the namespace's extents: one this
node lacks and no peer holds is `unavailable`, so repair's pull passes it
without asking anyone, as it does a lost extent. Since 0.90.72 the per-peer
lacks have covered catalogue objects too (they are filtered by the whole
referenced set), and since 0.90.76 the push sends them from that list. The
artwork route still asks peers for a poster nobody holds (1 to 2 s); using
the survey there would put its staleness on the viewer's path, which is the
operator's decision.

## 0.90.76: repair pushes what peers lack, not what the disk holds

No API, wire or on-disk changes.

Replication by diff, stage 3. When the survey's per-peer lacks come from
trie diffs (every extent-hosting peer answered, each list covering all that
is referenced, at the inventory's generation), the push pass works through
their union, sorted, instead of walking every object on this node's DATA
disks: a node whose peers lack nothing lists no directory to find that out.
A listed object this node no longer holds is passed over by a ledger lookup,
not read. Without such lists (a peer surveyed the old way, or lacks of
another generation) the pass walks the store as before; a change between
the two starts the push pass again. The push already sends a peer what it
is known to lack without probing. Not changed: how fast repair moves bytes.
Measured 2026-10-11, the bound between node-c and node-f is node-f's mobile
downlink, about 11 Mbps whatever the sender does (raw TCP, one stream or
four). Test: given a list, the push sends what it names and examines nothing
else, passes over a listed object no longer held, and an empty list
examines nothing.

## 0.90.75: repair's push is measured

No API, wire or on-disk changes. New observations:
`maintenance.repair.push_read_us` (each local read of an object to push),
`maintenance.repair.push_wait_us` (each batch, dispatch to the last answer)
and the gauge `repair_estimated_network_bps`, the bandwidth estimate repair's
credit is 0.9 of. node-c pushes about 0.78 MB/s with no viewer and one 4 MiB
extent a minute with one, on a 1 Gbps line, and a sending step takes about
6.3 s for two extents while node-f's data barrier averages 8.7 ms: these say
whether the time goes to the read, the round trip or the pacing between
steps, before repair's push changes (replication by diff, stage 3).

## 0.90.74: a trie diff asks in larger batches

No API or on-disk changes. Wire: a `trie_diff` records question carries up to
512 prefixes (children questions stay at 64); a 0.90.73 peer refuses one
larger than 64 and the asker surveys the tree instead.

Measured on 0.90.73 (2026-10-09): node-c's diff against node-f sent 955
questions for 12 MB of replies in 622 s, 618 s of it waiting on node-f; node-f's
against node-c sent 955 for 38 MB in 173 s. The nodes differ by about
570,000 extents, so most questions read records, 64 prefixes at a time, and
the cost was per question, not per byte. Records now go 512 prefixes a
question, and a peer refuses a prefix holding more than a leaf without
reading it (`ObjectTrie::Snapshot::records` takes a limit) instead of
reading each prefix twice. Tests: a records question of 512 prefixes
round-trips and a children question of 512 is refused; records under the
root of a 3,000-record trie are refused at a leaf's limit.

## 0.90.73: a pinned trie lives while it is used

No API, wire or on-disk changes.

On the cluster, node-c's first trie diff against node-f ran for about an
hour and then failed with `snapshot_gone`: node-f dropped the pinned snapshot
two minutes after the diff's root question, however recently the diff had
used it. A pin now expires two minutes after its last question. Each diff
now logs, per peer, the questions sent, the reply bytes, the time spent
waiting on the peer and the elapsed time, done or failed, and
`availability.diff_us` records its duration: the hour is to be explained by
measurement before the diff's batching changes.

## 0.90.72: the survey compares held ledgers

No API or on-disk changes. Wire: new cluster message `trie_diff` (49) and
reply (125), sent only to peers at 0.90.72 or later.

Replication by diff, stages 1 and 2
([proposal](TODO/archive/2026-10-09-replication-by-diff.md)). The trie gains a diff
surface: `ObjectTrie::Prefix` and `Summary`, and a snapshot answers, for a
batch of prefixes, the count and hash of each of the 256 subtrees one byte
below (computed from the records inside a leaf, which is what any trie
holding them would build) and the records below. `diff_tries` descends two
tries a level a round where their summaries differ and reads records once
both sides hold no more than a leaf below a prefix; `records_not_held` is a
merge join of one trie against others. Over the wire, a peer's `root`
answer pins its held snapshot under its hash (the last four, for two
minutes) so every round of one diff reads the same snapshot, or the peer
answers `snapshot_gone`; records are refused below a prefix holding more
than a leaf (`prefix_too_large`). The availability survey diffs this
node's held trie against each peer's when every extent-hosting peer runs
0.90.72 and each side has one DATA disk: `unavailable` is what this node
lacks less what any peer holds, and each peer's lacks are what this node
holds and the peer does not, within the inventory's referenced set (stamped
with the inventory's generation, which repair already checks). Otherwise,
or if any peer fails mid-diff, the survey asks about the namespace tree as
before. The debug survey line names the method (`diff`, `tree:<why>`,
`none`). Tests: a subtree reads the same alone, crowded and from disk; the
diff matches a model both ways round across sizes around a leaf; one change
among 20,000 costs two rounds and two leaves; the merge join matches a
model; the survey from diffs matches a model and a failing peer fails it;
the wire forms round-trip and refuse malformed input; two nodes survey by
diff once each knows the other's version.

## 0.90.71: a node's holdings have one identity

No API, wire or protocol changes. On disk: the held ledgers list packed
objects; `availability/holdings.bin` is no longer kept (removed at start).

Replication by diff, stage 0 ([proposal](TODO/archive/2026-10-09-replication-by-diff.md)).
What a store holds is now read as a frozen view of its held ledgers with an
identity: per disk the ledger trie's root hash, for the pool a hash over
(disk token, root) of every online seeded disk, and a count of ids that
stopped being held since start that never returns to an earlier value. The
availability survey keys its roll-up on the namespace and that identity and
nothing else, rolls up from the view, and answers peers from the view its
roll-up was made from. It no longer watches storage events, the store's
loss count or `indexed()` (removed, with the 30-minute wait for a presence
index to fill: a seeded ledger needs none, and while a disk is seeded no
roll-up is made). Fixed: a roll-up taken while a disk was absent stood until
the namespace next changed after the disk came back (a backend coming online
raised no storage event and changed no loss count), so peers pushed this
node extents it held. Fixed: packed objects were never in the held ledger
(`has()` answered them from the pack index), so the ledger was not the
record of what a disk holds; a pack put and removal now record, a seed
includes the packs, every open lists packed objects the ledger lacks (which
migrates the nodes' ledgers on their first start), and verification no
longer counts a packed object lost for having no file. Every pool backend
keeps a held ledger whatever `storage.ledger_cache` is. The roll-up is no
longer kept across a restart: it covered the presence index's warm-up, which
a seeded ledger does not have, so a restarted node answers peers from its
first pass's roll-up.
Tests: the identity moves with every put, removal and disk, returns to the
same value for the same holdings, and its removals never go back; a disk
coming back is surveyed with no namespace change; the ledger lists what the
packs hold, through a store keeping no ledger, a reopen and verification.

## 0.90.70: the memory limit shrinks, never refuses

No API, wire, protocol or on-disk changes. `runtime.memory_bytes` changes
meaning.

`runtime.memory_bytes` is the node's memory limit, 0 (the default) none
(operator, 2026-10-09). It caps the parts configured in bytes: the metadata
materialisation cache, the ledger caches and the in-flight budget
(`retained_memory_bytes`, which may be set beside it). When they total more,
the node starts anyway: each part shrinks by the same fraction, the
in-flight reserves with their budget, and a `MEMORY OVER LIMIT` WARN names
every part's configured and shrunk size. 0.90.69's version refused to start
and derived the in-flight budget from the limit; neither remains. New gauge
`memory_limit_bytes`. Test: parts that fit are unchanged; parts at twice the
limit are each halved, the reserves too; no limit, and a limit beside an
explicit in-flight budget, both start.

## 0.90.69: one memory budget, every part reported

No API, wire, protocol or on-disk changes. New setting: `runtime.memory_bytes`.

The retained-memory ledger admits heap held across asynchronous boundaries
(RPC frames, FUSE operations, publications, payloads, playback segments);
the large long-lived caches beside it each had their own cap, never counted
with it: on node-c the ledger's 768 MiB, the metadata materialisation cache's
512 MiB and the ledger caches' 64 MiB, over 1.3 GiB of caps on a 4 GiB Pi
that nothing checked together. `runtime.memory_bytes`, when set, is the one
budget: the metadata cache and the ledger caches come out of it, the
in-flight ledger gets the rest, and a budget that cannot hold all of them
and the in-flight reserves is refused at start with each part named. Unset,
nothing changes. Every part is now in the observation log once a minute:
`memory_budget_bytes`, `memory_in_flight_capacity_bytes`,
`memory_in_flight_bytes`, `memory_metadata_cache_bytes` (actual),
`memory_ledger_caches_bytes`, `memory_catalogue_bytes` (actual, read without
loading), beside `rss_bytes`. Test: a 1G budget leaves 704M in flight after
256M and 64M of caches; setting both knobs, or a budget below the parts, is
refused.

## 0.90.68: a dial in flight is waited for no longer than a dial

No API, wire, protocol or on-disk changes.

When a caller (a control RPC, the health thread) found another caller
already dialling the same peer, it waited, with no deadline, for that dial
to finish: its connect, its handshake (5 s per I/O), and the peer observer's
roster write. It now waits at most `connect_timeout`, as long as a dial of
its own may take, and fails as a refused dial does. From the lock audit's
last two holders (`RpcClient::mutex_`, `Membership::m_`): neither is held
across a socket call, file write or fsync. Test: a peer that accepts and
never answers holds the first caller in its handshake; the second is
refused within the bound.

## 0.90.67: tombstones out of the head record, in batches

No API changes. On disk and on the wire: SM19 (a tree-backed head that names
tombstone batches) and DLT11 (a delta that names or drops one). A node before
0.90.67 cannot read either, so during a rolling deploy the older node refuses
the newer one's heads until it is upgraded too.

node-c's head record was 2.67 MB, nearly all of it 46,092 tombstones held for
the 30-day grace, so every control `get_metadata` copied it and every
commit's accept decoded it, and both grew with recent deletes. Now each
mutation that retires objects in a tree-backed namespace writes one
tombstone batch: an immutable control object holding every object it
retired, sorted, at one retirement time, written with the tree's nodes,
claimed and replicated like them, and kept alive by both horizons. The head
names its batches (44 bytes each). Maintenance reads every tombstone from
the batches (the latest retirement per object wins; a batch it cannot read
is logged, its objects left to the sighting grace) and drops a batch whole
once its grace has run, as its tombstones retire together. A batch is never
rewritten: a tombstone whose object is referenced again is harmless (the
sweep still needs reachability, no claim and this node's own sighting
grace), and a later delete writes a later batch. The filesystem's and the
catalogue's retirement were two copies of one rule; both now call
`retire_objects()`. A tree-backed head that still holds inline tombstones
has them moved into batches by maintenance, an hour of retirements to a
batch at the hour's latest (at most an hour's more wait on a 30-day grace).
An inline namespace keeps its tombstones inline, as before.

Tests: SM19 and DLT11 round trip and re-encode to the same bytes, a merge
unions batches, tombstones are read latest-wins with an unreadable batch
counted; on a node migrated from a map to a tree, maintenance moves the
inline tombstones into batches, a delete writes one batch naming its
extents, maintenance reads both, and drops every batch after the grace.

## 0.90.66: job traffic and head repair are not control

No API or on-disk changes. Wire: torrent and ingest job messages
(`get_torrent_jobs`, `torrent_job_action`, `torrent_intent`,
`get_ingest_jobs`, `ingest_job_action` and their replies) are accepted in any
frame class; a node before 0.90.66 refuses them outside control, so during a
rolling deploy a peer's jobs read as unreachable until both nodes run it.

Every peer message that was not bulk data had to travel as control, so
background work rode the two-worker RPC control lane and could take its
memory reserve: the job view's polling every few seconds, the torrent
coordinator's intents and retries, and maintenance's head repair (a whole
history record from a peer). The job view's polling and the coordinator's
calls now travel as loader work, a user's ingest job action as viewer work
(`foreground`), and head repair as speculative work. Test: a job listing
sent as loader work and a job action sent as viewer work are both served.

## 0.90.65: a commit's metadata mutations go before background imports

No API, wire, protocol or on-disk changes.

Every metadata mutation a peer sends (a history entry, a commit's prepare,
its accept) went through one worker, first come, with one queue limit. A
commit's accept could wait behind a peer's background history imports and
checkpoint rewrites, and those imports could fill the queue and have the
accept refused. The worker now takes the oldest control-class mutation
first, then the oldest of the rest; within a class the order is unchanged,
and each sending flow awaits its own replies, so no dependency is reordered.
Background mutations are admitted only to three quarters of the queue's jobs
and bytes, so a quarter is always left for control. Test: with a background
import running and three more queued, a fourth is refused, a commit's accept
is still admitted, and it runs before the queued imports.

## 0.90.64: one limit for every password hash

API change: `POST /api/v1/users`, and `PATCH /api/v1/users/{id}` or
`/api/v1/users/me` when they set a password, can answer `429 try_later` with
`Retry-After: 1`, as `POST /api/v1/session` already did. No wire, protocol
or on-disk changes.

Sign-ins counted their scrypt checks against
`session.max_concurrent_password_checks`, kept below the control workers so
logins could never fill the control lane; creating an account and setting a
password ran the same scrypt outside that limit, so four at once filled all
four control workers. `PasswordWork` (one per node, in `Accounts`) is now
the one limit: a sign-in and a password-setting account change each take a
slot or are refused at once, never queued. Changing only roles hashes
nothing and takes no slot. Test: with every slot held, a sign-in and an
account creation both answer `try_later`, a roles-only change goes through,
and a sign-in succeeds once the slots are free.

## 0.90.63: horizons are frozen views of on-disk reference counts (object ledger stage 4, step 2)

No API, wire or protocol changes. New on disk: `<state_path>/ledger/referenced`
(two tries and a state file).

What the namespace refers to was held in memory up to five times over as
sorted id vectors (the census, `MaintenanceObjects`, `NamespaceReferences`,
the inventory and the release horizon), rebuilt by copying one to four times
a minute (on node-c, 0.7 to 1.7 s an inventory, about 0.45 s a release
horizon), and the census was walked whole at every start. Now:

- `ReferenceCounts` (LocalState's) keeps, per class, an `ObjectTrie` of
  reference counts: DATA extents one count per reference, so an extent two
  files share goes with its last reference, and the tree's own nodes. It is
  brought from root to root by the tree diff the census already used; a
  change is checked whole before anything is written, and a state file
  records the root it stands at, written dirty before a change and clean
  after, so an interrupted change makes the next count walk. A start
  carries on from the saved root by diff: no walk.
- Both horizons are `ReferencedSets` over frozen views of those counts
  (0.90.62), plus small sorted sets beside them (the catalogue's objects,
  conflict alternatives). Building one copies nothing that grows with the
  library. The release horizon and the inventory may be views at different
  heads, each exactly its own head's set, as before (operator, 2026-10-09).
- Repair, DATA and control GC, and claim release take an `IdLookup` (a
  sorted span, or a horizon's lookup) instead of a span. When the survey
  has not said what this node lacks, maintenance lists the inventory once as
  repair's pull list, as repair walked the live set before.
- `storage.ledger_cache` is now split three eighths to the claims, a
  quarter to the reference counts, a sixteenth to the control held ledger,
  the rest to the DATA held ledgers.

Tests: the census-follow test compares the counts' views with a walk after
each change; reference counts survive a reopen, refuse a change that takes
out what is not counted, and an interrupted change leaves no root.

## 0.90.62: frozen views of a ledger trie (object ledger stage 4, step 1)

No API, wire, protocol or on-disk changes.

`ObjectTrie::snapshot()` returns a frozen view of every record, readable
from any thread while the trie goes on changing: later writes, checkpoints
and node-file rewrites leave it as it was. A view holds the root it was
taken with and its own descriptor on that root's node file, so a rewrite
that replaces the file cannot pull it away (the old file's space returns
when the last view of it goes). The node cache is now shared by the trie and
its views, thread safe, and keyed by node-file generation and offset. Stage
4 builds the horizons on these views (operator, 2026-10-09: frozen views,
not the newest head). Test: a view read by four threads while its trie is
rewritten thirty times keeps exactly its records and hash.

## 0.90.61: metadata journal compaction holds no reader

No API, wire, protocol or on-disk changes.

`MetadataReplica::compact()` wrote the checkpoint and emptied the journal
holding the replica's lock, so every reader of the replica (a control
`get_metadata`, a commit's accept) waited on the checkpoint's fsync.
Compaction now reads the committed head under the lock and writes both files
after releasing it, holding only the durable-mutation lock: every journal
append takes that lock, so the journal cannot grow while it is replaced. The
order stays checkpoint first, then the emptied journal. Test (Linux): a
compaction held at its checkpoint fsync leaves a reader answering, and the
compacted replica reopens at its head.

## 0.90.60: the ledger check resumes after a restart

No API, wire or protocol changes. New on disk: `verify-next` in each held
ledger's directory.

The check of each held ledger against its disk kept its place in memory, so
every restart began it again at the first directory; with deploys every hour
or two, a pass of 4.5 hours or more never finished (node-c had reached
33,196 of 65,536 directories, node-f 10,513, both with nothing to correct when
0.90.59 restarted them). The next directory is now kept in the ledger's
directory and a restart resumes there. Test: a store that checked 100
directories and restarted finishes its pass in the other 65,436.

## 0.90.59: a first-start seed holds no write up

No API, wire, protocol or on-disk changes.

A store's first start on a held ledger seeds it from the walk. The seed held
the ledger's flush lock while it built the trie and wrote it (2.8 s on
node-c), so every put and removal in that time waited in its flush. Until the
seed completes nothing reads the ledger, so a flush now leaves its changes
queued; the seed builds without the lock, marks itself seeded under it, and
applies what was queued after its snapshot. Only a node seeding for the
first time (a new or returning one) is affected. Test: a flush during a seed
held open returns at once, and what it queued is applied over the seed
(shown to fail with the old locking).

## 0.90.58: the ledger check paced by time

No API, wire, protocol or on-disk changes.

0.90.57 checked one or sixteen directories each time maintenance woke, but a
quiet node wakes about once a minute (`maintenance_wakeups` 1 a window on
node-c), so a pass would have taken days. The check now paces by time: four
directories a second, one every four seconds while viewers or loaders are
active, at most 256 a wake; a pass of 65,536 takes about 4.5 hours idle, and
the next starts a day after. Progress is counted as
`ledger.verify.directories`, and a finished pass is logged as `storage held
ledgers verified against the disk`.

## 0.90.57: the held ledger checked against the disk

No API, wire, protocol or on-disk changes.

Once seeded, a store's held ledger is its whole answer to "do I hold this",
and repair trusts that answer. Until now nothing noticed a file that went
missing behind the store's back (a disk fault, a repaired filesystem): the
ledger kept saying held, so repair never put it back. Maintenance now checks
every store's ledger against its disk, one `objects/xx/yy` directory at a
time, compared both ways with the ledger's ids under that prefix: a file the
ledger does not list is recorded held, and a listed object with no file is
recorded gone and counted a loss (a packed one is just recorded). It paces:
one directory a pass while viewers or loaders are active, sixteen otherwise,
and a pass a day. Corrections are logged as `storage held ledger corrected`
and counted as `ledger.verify.recorded` and `ledger.verify.lost`. Test: a
seeded store with one file deleted and one written behind its back is
corrected in one pass, and a second pass finds nothing.

## 0.90.56: a start replays little of the claims journal

No API, wire, protocol or on-disk changes.

On 0.90.55, node-c's restart spent 7 s from the cache scan to metadata ready,
against 2 s on 0.90.54: it replayed the 8.8 MB `claims.log` 0.90.54 left,
through the trie, and kept doing so on every start until maintenance next
compacted, which a log of re-claims that change nothing can put off to 64
MiB. A checkpoint now saves only changed nodes, so it is cheap: one is taken
once the log reaches 4 MiB, on the write path, and at the end of a start's
replay, so a start replays at most about 4 MiB once. The control trie's
share of the claims cache goes from an eighth to a quarter (node-c's control
claims are 46 MB of nodes against 60 MB for DATA). Test: a start that replays
a long journal checkpoints it (shown to fail without the checkpoint).

## 0.90.55: retention claims in the ledger (object ledger stage 3)

No API, wire or protocol changes. On disk: the claims move from
`<state_path>/retention/checkpoints/` and `claims.current` into one
`ObjectTrie` a class, `retention/ledger-data` and `ledger-control`;
`claims.log` stays, as their journal.

The retention store kept every claim in two in-memory maps that grew with the
library, and a checkpoint rewrote all 256 shards of them. Each object's
observed-remove state is now a record in its class's trie: an add, release
or prune is journaled in `claims.log` and fsynced, then applied to the trie,
and a checkpoint saves only the changed nodes and empties the log; replaying
the log over a checkpoint is idempotent. A checkpoint runs at the old
thresholds and also once 8,192 objects have changed, which bounds what the
tries hold unsaved. Memory is the tries' cache: half of `storage.ledger_cache`,
mostly to the DATA class; the control store's held ledger now takes a
sixteenth of it and the DATA backends' the rest. `prune_unclaimed` is now
journaled, so a pruned row stays pruned across a crash.

The trie's values are byte strings of up to 16 KiB (they were a u64), and
its root is format 2. A format-1 trie (0.90.54's held ledgers) is read once
at open and rewritten, each value its eight big-endian bytes; held ledgers
are not reseeded. The first start on 0.90.55 moves the shard checkpoint and
the log after it into the tries; the first checkpoint after that removes
the shard files. A node cannot go back to 0.90.54 after that first start:
the log holds prune frames it does not read.

Tests: claims checkpoint into the ledger and survive a restart, with later
claims from the log alone; a large batch checkpoints on its own; a prune
survives a restart; hand-built shard files and log move into the ledger,
claims and tombstones alike, and are removed at the first checkpoint; a
hand-built format-1 trie opens with every record and is rewritten.

## 0.90.54: a restarted store knows what it holds (object ledger stage 2)

No API, wire or protocol changes. New on disk: `<state_path>/ledger/`. New
setting: `storage.ledger_cache` (default `64M`).

Each store (every DATA backend and the control store) keeps a held ledger:
which loose objects it holds, in an `ObjectTrie` on the state device, each
change journaled before it applies. The first start on 0.90.54 walks the
store once, as every start did before, and seeds the ledger from the walk in
the background; from then on a start reads the ledger and is indexed at
once: no walk. node-c's walk took 525 to 1,180 s for 807,000 to 840,000
objects. Once seeded the ledger is `has()`'s answer, packs aside, and the
walked index is dropped, so presence costs the ledger's cache, not memory per
object. A put, a removal and a pruned empty file are recorded and flushed
before the call returns; the journal's sync happens without the lookup lock,
so a lookup never waits on another write's sync. A loose file the ledger
does not list (a crash between the file and its record) is recorded by the
read that finds it. Tests: a restarted store is indexed at once and answers
for what was written and removed, without a walk (shown to fail with the
ledger's answer switched off), and a read records an unlisted file across a
restart.

## 0.90.53: the object ledger's trie and its journal (stage 1)

No API, wire, protocol or on-disk changes for a running node: the trie is
built and tested, not yet used.

The retention store's journal (sealed frames, fsynced per append, replay
stopping and truncating at the first torn frame) is now `SealedJournal`, the
one crash-safe journal the store and the object ledger share; the retention
store runs on it unchanged, with the same files and format. It also appends
unsynced frames, syncs them together and reads one back by offset, which is
how the ledger keeps its nodes.

`ObjectTrie` is one class's ledger on disk: a radix-256 trie of object ids
and 64-bit values whose shape and hash depend only on its records, changes
journaled before they apply, copy-on-write checkpoints that publish a new
root, a page cache of bounded size, and a node file rewritten once it holds
more superseded nodes than live ones. Tests: every operation against a
model, the hash independent of write order (including subtrees that grow
and collapse), reopening, a crash at each step of a checkpoint, a torn
journal, the rewrite, and a trie larger than its cache. Measured on the
laptop with 224,000 records and a near-full journal left behind: open in
437 ms, a cold lookup 10 us, the cache within its bound.
Design: `TODO/archive/2026-10-08-on-disk-object-ledger.md`.

## 0.90.52: a restarted node answers its peers at once

No API or wire changes. One new file: `<state_path>/availability/holdings.bin`.

A node answers peers' questions about what it holds from its holdings
roll-up, and does not build one while its store's presence index fills:
17 to 20 minutes after a restart on node-c's hard disk, 807,076 objects.
Until then it refused every question ("holdings are not rolled up yet"), so
node-f's survey failed after each of node-c's restarts, and a read no node can
serve took 6 to 16 s to be refused instead of 0.2 s. Each roll-up of a
stored namespace tree is now kept on disk, about 50 bytes per tree node, and
a restarted node answers from it until it rolls up again. It is dropped as
soon as the node loses anything, the condition under which a roll-up in
memory already stopped answering. A survey's failed peer is now logged with
the peer's own reason.

## 0.90.51: a survey that could ask no host calls nothing unavailable

No API, wire, protocol or on-disk changes.

The availability survey asks the hosting peers it can reach which extents
they hold; what none holds is unavailable, and reads refuse it at once and
repair's pull passes it by. With no hosting peer reachable (a session flap,
or a peer restarting), the survey asked nobody, so "every peer described
it" was vacuously true and everything this node lacks was called
unavailable: node-f published 686,296 unavailable extents against about
204,000 at 20:55Z on 2026-10-07, when node-c dropped out of its active set
for a moment. A node that can reach no host while it knows other hosts
exist now keeps its last survey and asks again with backoff; a node that
knows no other host surveys alone as before. A peer that cannot answer is
now logged with its reason.

## 0.90.50: repair never deletes a copy it has nowhere to send

No API, wire, protocol or on-disk changes.

Repair drops a node's local copy of an object the node does not own once
enough owners hold it: kept by at least `min(replication, owners)` nodes.
A node that hosts no extents and knows no node that does (a draining node
just after a restart, before its peers are seen) has no owners, so the
target was zero, "enough owners hold it" was vacuously true, and repair
deleted the copy, possibly the only one. The condition goes back to the
first repair code. A copy is now dropped only when at least one owner is
known to hold it. A test runs repair on a lone non-hosting node and checks
nothing is removed; the drain test that failed on node-f about 1 run in 25
was this.

Exposure: node-c has always hosted extents and node-f has since 0.55.1
(2026-09-24); a hosting node is its own owner, so its target is never zero.
node-f did not host from at least 2026-09-15 to 2026-09-24, when a restart
could have dropped a copy it alone held; no record says whether it did.

## 0.90.49: no number of large replies crowds out a ping

No API, wire, protocol or on-disk changes.

A peer session's outbound queue (256 messages, 128 MiB) was shared by every
message on it, and a large metadata reply is a control frame like a ping,
so enough large replies could make a ping, a membership update or an
account sync fail with "peer outbound queue full". A message of 64 KiB or
less now keeps a reserve of 32 messages and 8 MiB that larger messages
cannot use; one decision serves both ends of a session.

`test_yaml_config` sets three password checks against four control
workers, which the 0.90.48 rule requires; the new configuration test uses
the current `storage.data.backends` form.

## 0.90.48: logins can never fill the control lane, and liveness never queues

No API, wire, protocol or on-disk changes. One configuration rule.

The HTTP control lane had two workers, and up to two password checks
(scrypt, tens of milliseconds each on a Pi, including the dummy check for
an unknown user) could run on it at once, so two logins held `/health` and
`/status` behind them. `/api/v1/health` is now answered by the reactor
itself from two atomics, never queued for a worker; the control lane
defaults to four workers; and `session.max_concurrent_password_checks` must
be below `catalogue.api.control_workers`, or the node refuses to start.
Neither node sets either key.

## 0.90.47: /status waits on no probe and no roster write

No API, wire, protocol or on-disk changes.

Three locks that `/status` reads were held across slow work. The
connectivity check held its status lock across UPnP discovery, the
external-IP lookup and the TCP self-probe, seconds each; a check now works
on a copy under its own lock and publishes the result. Membership held its
lock across the known-node roster's fsync, on the gossip path; the roster is
now encoded under the lock and written after it is released, in the order
it was encoded. The inbound resolution held its lock across its file's
fsync on every apply; it is now written from a copy after release. Tests
hold the slow part and read the status meanwhile.

A test of the absence horizon had 20 ms between its sleeps and the edges
it checks, and crossed one under a loaded suite; each check is now 70 ms or
more from its edge.

## 0.90.46: a change to an account holds no request that reads accounts

No API, wire, protocol or on-disk changes.

Every authenticated request reads the account table under its lock. A
password change, an account created, or an account replicated from a peer
held that lock exclusively across scrypt (tens of milliseconds on a Pi) and
two fsyncs, and a set of replicated accounts was written once per record.
A password is now hashed before any lock; a change edits the table in
memory and copies it, then seals and writes it after releasing the table,
under a separate lock that keeps writes in order; a replicated set is
merged and written once. A test holds the account file's fsync and reads
the table meanwhile.

## 0.90.45: a checkpoint write holds no reader of the metadata replica

No API, wire, protocol or on-disk changes.

When the committed head moves, the replica rewrites its checkpoint, which
can be hundreds of MB. Five paths wrote it while holding the replica's lock:
importing a peer's history (`import_history`), re-anchoring history, and
setting a head aside, expiring set-aside heads or clearing them. Every
control-lane metadata read and `/status/diagnostics` waited behind the write,
and the two RPC control workers could fill. They now do what accepting a
commit already did: refresh the head in memory and empty the journal under
the lock, then write the checkpoint after releasing it, still under the
replica's durable-mutation lock so checkpoint writes stay in order. A test
holds the checkpoint's fsync and reads the replica meanwhile.

## 0.90.44: control's commits are timed in the observation windows

No API, wire, protocol or on-disk changes.

Four new histograms in the observation windows, in microseconds:
`metadata.journal_sync_us` and `metadata.history_sync_us` (the metadata
store's fsyncs), `fuse.journal_sync_us` (the FUSE operation journal's), and
`durability.barrier_us.<directory>`, one per filesystem a durability domain
syncs, named after the directory it was made for: the control store's
(`metadata-objects`) or a DATA backend's. Whether control waits on the disk
is now read from the record rather than from a probe.

## 0.90.43: bulk writes keep no backlog for a control commit to wait on

No API, wire, protocol or on-disk changes.

Control's state (the metadata replica, `state/`, the FUSE operation journal)
shares each node's root filesystem with three bulk writers that left their
data dirty: write staging in `state/tmp`, the cache's object files and
playback's spilled fragments. On ext4 a small fsync commits the journal,
which can wait for every other file's dirty data; on node-f, an 8 GB buffered
write beside it made 9 of 80 small fsyncs take 122 ms to 3.3 s against
4 ms. Write staging now starts writeback every 8 MB and waits for the last
window before starting the next, so it holds at most about two windows
unwritten; a cache object or a spilled fragment starts its writeback as
soon as it is written. Nothing here is a durability change: no fsync is
added. Linux only.

## 0.90.42: a node clears the write files it abandoned

No API, wire, protocol or on-disk changes.

A write handle removes its staging file in `<state_path>/tmp` when it
finishes, but one open when the process stopped stayed for good: node-c
held 23 of them, 26 GB, from crashes on 7 and 9 September. The filesystem
now removes the node's own `write.<node id>.*` files when it is constructed,
before any handle can hold one, and logs what it removed. Another node's
files and anything in a subdirectory are left alone.

## 0.90.41: a response is sent at the pace of the client's link

No API, wire, protocol or on-disk changes.

Every HTTP socket takes at most one chunk the wire has not yet sent
(`TCP_NOTSENT_LOWAT`, the stream chunk size), so the reactor's sends, and
the viewer presence each one notes since 0.90.40, follow the client's link
instead of running a 4 MB send buffer ahead of it: at a viewer's 5 Mbit/s
that buffer was six seconds of bytes, past the two-second quiet window
after which maintenance counts the node idle.

## 0.90.40: a draining response keeps its viewer present

No API, wire, protocol or on-disk changes.

The HTTP reactor notes a request's work class with every send, not only
when its handler runs. A direct-play range or a web asset draining to a
client over a slow link is viewer work for as long as it flows, so
maintenance's pacing sees the viewer until the last byte leaves. Before,
presence lasted two seconds past the handler: a 60 s download from the
viewer's site ran through 41.9 MB of unpaced repair on the same uplink,
and a direct-play movie waited behind it.

## 0.90.39: control frames no longer wait behind a full link

No API, wire, protocol or on-disk changes.

Every peer socket, on both lanes and both ends, asks for BBR congestion
control. Measured on node-c under repair: the DATA socket to node-f held its
20 Mbit/s uplink with cubic, and the bottleneck's queue raised both lanes'
round trip from 77 ms to 250 to 320 ms; the idle control socket restarted at
a congestion window of ten, so a catalogue shard crossed in several of those
round trips (0.9 to 4.6 s). BBR keeps the queue near empty and is exempt
from the slow-start restart. Where the kernel does not offer it, the node
warns once and keeps the system default.

## 0.90.38: a request's DATA work carries the request's class

No API, wire, protocol or on-disk changes.

An HTTP request carries its work class from the route table
(`HttpRequest::work`), and what it sets going in the DATA store carries it
down, as `frame_for(work)`. A person matching a file, choosing artwork,
uploading artwork or saving an item in the editor is a viewer: the artwork
staged and proven for them is admitted as viewer work, ahead of loaders and
never refused for disk pressure. The scanner's own matching shares those
paths and stays speculative. Control requests move no DATA: their frame is
refused at DATA admission.

## 0.90.37: what work may wait on is said apart from its class

No API, wire, protocol or on-disk changes.

A work context carries the waits it allows beside its class. By default a
class allows what the laws let it wait on: control its own state device and
locks, never the DATA device or the network; every other class anything.
Work may allow itself less, never more. The wait guard checks an operation's
declared waits against what the work allows.

The catalogue and manage API reads that must answer from memory were
spelled as control work to get that refusal. They are now what they are:
viewer-class work allowing only waits on this node (`local_waits`). A cold
catalogue is still refused to them rather than loaded on the request
thread.

## 0.90.36: an API request is viewer work, and a viewer present

No API, wire, protocol or on-disk changes.

**The service's route table gives each HTTP request its work class.** The
health, status, session and account routes are control-class (law 1: a node
saturated serving viewers still says what is wrong with it); every other
route is viewer-class. The HTTP server runs control requests on its control
pool and every other class on its data pool, as before, now from the class
rather than its own list of path prefixes.

**A served request marks its class present.** Someone browsing the
catalogue, editing or managing files is a viewer present on that node:
maintenance paces repair and other background work down while they are
there, the DATA arbiter treats a viewer as present under disk pressure, and
FUSE publication takes its share. A request refused for want of a session
marks nothing.

## 0.90.35: one definition of work class

API change in status diagnostics only: `repair.paced_by` lists `viewer`,
`loader` and `peer_viewer` (was `playback`, `mounted_filesystem`, `loader`,
`peer_playback`). No wire, protocol or on-disk changes.

**Work has one class, read everywhere.** `WorkClass` (control, viewer,
loader, speculative) and `work_class(FrameType)` are the only place a frame
becomes a class. The retained-memory ledger's `MemoryClass` and four copies
of the same mapping are gone; DATA admission, the activity clocks, FUSE's
publication pacing, maintenance's pacing and status all read the one class.
Presence is per class: a viewer is present when viewer-class work was,
whichever viewer frame carried it.

**Three reads were in the wrong class**, found by the audit:
- FUSE prefetch for mount reads ran as viewer work (`read_ahead`) while the
  mount reads it serves are loader work; it is now loader work.
- The scanner's reading of embedded music tags and artwork ran as viewer
  work; it is now speculative.
- `FileSystem::open_read(path)`, a read nobody is viewing, defaulted to
  viewer work; it is now speculative.
Each was admitted ahead of loaders, never refused for disk pressure, and
counted as a viewer present.

FUSE publication now yields to any viewer-class work, not only playback;
with the reclassification above, the node's own reading no longer counts.
Control cannot form DATA work (unchanged; now stated through the class).

## 0.90.34: commits owed to the peers cost their claims, not their snapshots

No API, wire, protocol or on-disk changes.

**A large import ran node-c out of memory.** A 6 GB torrent finished, and
its import made several metadata commits a second. Each commit owed to the
other node kept two full encoded metadata snapshots (about 2.5 MB each) and
the decoded snapshot, until the replicator had made its claims on the peer;
those claims ran 0.8 to 2 s each over a loaded WAN, so the backlog grew by
megabytes a commit. The node went from 1.15 GB to 2.1 GB in a minute and
the kernel killed it (2026-10-06 21:16Z). The only bound was a count of
1,024 commits.

The claims a commit makes on the peers are now worked out once, when this
node makes its own, and an owed commit keeps only those object ids. Only
the newest head is kept for offering, since its history carries the rest.
The queued claims are bounded at 32 MB of ids; past that the oldest are
dropped, as before, and the peer's own head and repair cover them. The
peers' share no longer decodes the parent snapshot again.

## 0.90.33: a catalogue write copies only the shards it changes

No API, wire, protocol or on-disk changes.

**Every catalogue write copied the whole catalogue first** (about 15 MB:
6,897 items and 6,289 media profiles), then worked out which shards it had
changed. A write now edits a draft over the installed view: reads fall
through to the view, a shard is copied only when the write first changes
it, and the commit takes the copied shards as they are. A match, an edit,
a media profile or a torrent's import copies one shard, not the catalogue.
This covers every write: item writes, Clear Metadata, unbinding, media
profiles and indexes, and the scanner's reconcile, which is the match path.

**Released data is exact.** The DATA objects a write stops referring to
(artwork, media indexes) are released only when no shard it left untouched
still refers to them. A media index pruned with its media is now released;
it was kept before.

A DEBUG line per catalogue commit, `catalogue commit`, gives the shards
touched and the prepare and publish times.

## 0.90.32: the catalogue view is held shard by shard

No API, wire, protocol or on-disk changes.

**A catalogue change decodes only the shards it touched.** The installed
catalogue is now one decoded shard per manifest slot, shared by pointer
between views. Installing a new root decodes only the slots whose shard id
changed and keeps the rest; a one-item change from another node decoded
all 64 shards (316 ms on node-c) and now decodes one. A commit builds its
successor from the slots it touched, found by a merge walk over the
installed shards that hashes only the keys it adds, and keeps every other
shard of the view it started from.

A file bound to more than one item resolves to the lowest item id for
hydration, and the manage API lists a conflict's items in id order, as
before, now independent of the order the catalogue is walked in.

## 0.90.31: what an installed catalogue holds

No API, wire, protocol or on-disk changes. A DEBUG line at each catalogue
install, `catalogue installed`: the root and generation, whether the view
came from the commit that wrote it or was loaded from the control store,
items, the estimated resident bytes, the install time and the running
install and load counts. Metadata and the catalogue estimate resident
bytes with the same helpers.

## 0.90.30: the maintenance inventory reads the installed catalogue

No API, wire, protocol or on-disk changes.

**One catalogue repair per pass, not two.** Building the maintenance
inventory ran the catalogue's repair a second time each pass (a conflict
reconciliation that could commit, an install and a convergence). The
inventory now reads the installed catalogue against the head, and its
catalogue half is complete exactly when the installed root is the head's
root, not when a repair happened to succeed. Destructive GC is fenced on
that fact as before.

**A commit's own catalogue is not decoded again.** The installer sees a
commit's head change before the committing thread installs what it wrote,
and decoded the whole catalogue from the control store each time (82 to
98 ms per commit on node-c). A commit now stages its catalogue first; an
install that finds that root at the head takes it.

## 0.90.29: catalogue convergence sends only what a node lacks

No API, wire, protocol or on-disk changes.

**Maintenance's catalogue stage took 20 to 30 s and sent 5.4 MB each time.**
Offering the catalogue's control objects to the other nodes sent the
manifest and every shard, in full, one blocking call at a time, without
asking what the node already held: 65 objects and 5.4 MB, 21.8 s on node-f
and 30.6 s on node-c, at every start, after every catalogue commit and on
each membership change, with the maintenance thread blocked throughout.
It now asks each node what it lacks in one batched question and sends only
that, pipelined, as background work: a node that already holds the
catalogue costs one round trip. The commit path's claims do the same, from
the same code. The `catalogue control convergence` DEBUG line now reports
the objects and bytes sent.

## 0.90.28: catalogue stage timing

No API, wire, protocol or on-disk changes. DEBUG lines that say where a
catalogue maintenance pass spends its time: `catalogue loaded` (shards,
bytes, items, profiles, read and decode time of a full load),
`catalogue control convergence` (objects, bytes, nodes and send time when
the root's control objects are offered to the nodes present) and
`catalogue repair` (reconcile, install and convergence time of a pass that
took a second or more).

## 0.90.27: the catalogue view follows the head

No API, wire, protocol or on-disk changes.

**One install point.** A node's catalogue view is now installed in one place
only, from this node's own metadata head, and only when the head's catalogue
root changes. A commit installs what it wrote without reading it back. A
background installer follows every head change (`NodeEvent::metadata`): a peer's
catalogue edit shows here as soon as it reaches this node's head, rather than
at the next maintenance pass, and several head changes at once become one
install of the latest. An install that cannot read the new root keeps the
previous view serving and is tried again on the next head, membership or
storage change.

**Removed:** the polling refresh, its cache lifetime (`metadata_cache_ms` no
longer affects the catalogue; the metadata manager still uses it) and the
0.90.26 generation guard, which one install point makes unnecessary.
Maintenance offers the installed root's control objects to the nodes present
when the root or the membership changes, and decides a standing catalogue
root conflict, serialised with every other catalogue write.

The coalesced-burst test now counts installs against the distinct roots the
burst committed, in place of a repair count against an invented ratio.

## 0.90.26: the catalogue view never steps backwards

No API route, wire, protocol or on-disk changes. The English message of a
revision conflict changes; its code does not.

**A write could be refused straight after a successful one.** A node's
catalogue view is installed by two paths: a mutation caches what it
committed, and a background refresh caches what it read. A refresh that read
its view before a commit and cached it after put the older catalogue back,
so the next write with the revision just returned was refused as
`catalogue item revision changed` (409). The view now never installs an
older metadata generation than the one it holds.

**Revision conflicts name the item and both revisions:**
`catalogue item revision changed: <id> expected N, now M`.

The plan that replaces the two install paths with one is
`TODO/2026-10-06-catalogue-materialised-view.md`.

## 0.90.25: Clear Metadata puts files in the unmatched list (experiment)

API behaviour change; the route, request and answer are unchanged. No wire,
protocol or on-disk changes.

**Clear Metadata no longer rematches.** `DELETE /api/v1/catalogue/items/{id}/metadata`
removes the item and everything beneath it, as before, and now puts each of
their files in the unmatched list as it is, to be identified by hand. It
queued the files for an automatic rematch, which matched them straight back,
often to the same wrong title: a clear of "300" was rematched within the same
second to "My Poetic Works 300 Yen". A conflict on `If-Match` is now
`409 catalogue_conflict`, as on the other title-file routes.

## 0.90.24: repair pushes from what peers hold (experiment)

No wire, protocol, API or on-disk changes.

**Repair learns what a peer holds from the peer's own holdings.** After each
availability survey, this node asks each peer about only the subtrees it does
not hold whole and this node holds something under, and keeps the extents the
peer lacks. Repair's push pass uses that instead of asking the peer about
objects 16 at a time: an object every owner is known to hold settles without a
question or a send, and one a peer lacks is sent without asking first. What
is not known (an object outside the namespace, a peer that could not say, or
holdings from an older generation than the inventory) is asked about as
before.

## 0.90.23: repair pulls what this node lacks (experiment)

No wire, protocol, API or on-disk changes.

**Repair's pull pass works from this node's holdings, not a walk.** Each
holdings roll-up now also lists the namespace's extents this node lacks: a
descent into only the subtrees the roll-up does not count as held whole. The
pull pass considers that list and the catalogue's own objects, instead of
every referenced object, so a node that lacks nothing pulls nothing and one
that lacks much fetches exactly that.

## 0.90.22: repair does not slow itself (experiment)

No wire, protocol, API or on-disk changes.

**Background work yields to other work's CPU, not its own.** Repair's byte
credit was scaled down whenever the whole process used more than
`maintenance.cpu_target` of a core, and repair's own reading, decrypting and
hashing counted toward that, so repair slowed itself to about half its rate.
The maintenance thread's CPU no longer counts.

**A torrent's `swarm.availability` is computed.** The engine was not asked for
it, so it read 0.

## 0.90.21: repair stops crawling (experiment)

No wire, protocol, API or on-disk changes.

**The pull walk passes settled objects without spending its budget.** A
repair step examined at most 64 objects, one step ran per maintenance pass,
and a pass on node-f took 11 to 16 s. Over a live set of about 919,000 objects,
nearly all of them needing nothing, a pull walk took days, and repair
transferred nothing while it lasted. An object that is not this node's, is
already held, or is known unavailable is an index lookup and now passes
without counting, up to 65,536 a step.

**Rebalance reads nothing on a node with one backend.** It read and verified
64 whole objects every pass, 3 to 4 s of disk on these single-disk nodes, to
find there was nowhere to move them.

## 0.90.20: torrent jobs say what the swarm holds and where their ingest is (experiment)

API addition: `swarm` and `ingest_node_id` on torrent jobs. No wire, protocol
or on-disk changes beyond those fields in the cluster job view.

**A torrent job reports its swarm**: the seeds and peers trackers report, and
the availability of the torrent among connected peers. A download that stalls
with peers but no seeds can now be told apart from one nobody can complete.

**A torrent job names the node holding its ingest job** (`ingest_node_id`).

## 0.90.19: one MusicBrainz rate-limit answer no longer refuses search for a minute (experiment)

API addition: `retry_after_ms` on `provider_unavailable`. No wire, protocol or
on-disk changes.

**The MusicBrainz gate backs off as MusicBrainz asks.** After a failure or a
rate-limit answer it waits for the Retry-After MusicBrainz gives, else 2 s,
doubling to 60 s; a success resets it. It refused every MusicBrainz request on
the node for 60 s after any one failure.

**The editor waits out a short backoff.** An editor request (search, match,
release tracks, artwork) waits out a backoff of up to 5 s and tries a failed
request once more. Background matching is refused at once and defers, as
before.

**`provider_unavailable` says when to try again**: `retry_after_ms` in the
error and a `Retry-After` header, when the node knows
([API conventions](docs/api.md#providers)).

## 0.90.18: every list call pages (experiment)

API change, additive except for order. No wire, protocol or on-disk changes.

**Every list call takes `limit` and `cursor` and answers `next_cursor`**
([API conventions](docs/api.md#lists)). Without `limit` a list answers in
full, as before. A cursor is a position, so an entry added or removed between
pages is never seen twice.

**Lists come in key order.** Catalogue items are ordered by id where they were
ordered by title; hints and unmatched files by hint id where they were ordered
by priority; a directory's entries by name where directories came first.
Clients sort for display.

**Search's `limit` is 1 to 1000** (it accepted 0); it still defaults to 50,
and its cursor is a position in the ranking.

## 0.90.17: configuration without dead settings (experiment)

Configuration change: three keys are gone, and a file that still sets one is
refused at startup as an unknown key. No wire, protocol, API or on-disk
changes.

**`fuse.recovery_commit_workers` and `fuse.foreground_commit_workers` are
removed.** Neither had any effect: restored spool publishes as ordinary loader
work, bounded by `commit_workers`.

**`catalogue.api.max_queued_connections` is removed**; the setting is
`max_connections`.

**The example configuration's comments describe the system as it is**, without
history.

## 0.90.16: an album's tracks share one provider lookup (experiment)

No wire, protocol, API or on-disk changes.

**Every editor call about one record takes the same provider set.** The
editor's four provider sets each keep their own cache, and calls took them in
turn, so each track of an album went to a set that had not seen the release:
MusicBrainz was asked for it again (paced to one request a second) and the
cover looked up again, 1.2 to 1.8 s per track. A call now takes the set chosen
by its record, which has the release cached; other records spread over the
other sets.

## 0.90.15: a title's files: unmatch and delete (experiment)

New API routes; nothing removed or changed. No wire, protocol or on-disk
changes.

**`DELETE /api/v1/catalogue/items/{id}/media/{media_id}` unmatches one file.**
The binding goes and every file with that content is put in the unmatched
list as it is, to be identified by hand: no provider is asked, and a scan
does not reopen it.

**`DELETE /api/v1/files/<path>` deletes one path; `DELETE
/api/v1/files?hash=macha:<id>` deletes every path holding that content.**
Content stays bound while any path holds it; once none does it is unbound at
once.

**An item left with nothing is removed by any of the three**, with each
season, show, album or artist above it left with no children, whether the
scanner or a person made it. Each call is one catalogue commit.

## 0.90.14: a matched album's cover is not fetched again (experiment)

No wire, protocol or on-disk changes. One API change in wording only.

**A match reuses artwork this node already stored from the same URL.**
Matching each track of an album downloaded the album's cover again (about
2 s from the Cover Art Archive) and waited for it to be durable (0.5 s) before
the commit. The scanner keeps the artwork each provider image URL was stored
as; while this node holds it, a match takes it as it is.

**A provider that cannot answer is reported as "Provider unavailable".** The
code is still `provider_unavailable`; the message no longer passes on internal
reasons such as the MusicBrainz gate's backoff ("circuit open"). The reason is
logged with the provider.

## 0.90.13: the mount commits without waiting for a viewer (experiment)

No wire, protocol, API or on-disk changes.

**The mount's namespace commits are not held for a viewer.** A create,
mkdir, rename or unlink through the mount waited, behind a file being played,
for the loader's share of the node before its commit: about three seconds
after the last playback request before the API saw it. A namespace batch is
one bounded local commit, as an API caller's is, and publishes at once; the
viewer's share paces the bytes.

**The unmatched list checks each file once**, through the media index and a
stat-only read, where it read every file's whole extent list twice.

## 0.90.12: the survey, the path table and discovery follow the change (experiment)

No wire, protocol, API or on-disk changes.

**The availability survey asks about what the last one did not settle.** A
survey keeps what it found at each tree node every peer answered for. While
no peer's holdings have changed and this node has lost nothing, the next
survey asks its peers only about the tree nodes the new tree does not share
with the last, where it had descended the whole of what this node lacks. A
tree node a peer could not describe is not kept, so it is asked about again.

**The path table is the last one with the tree's differences applied**, under
the same conditions and when neither survey left anything unknown. It was a
walk of the whole namespace after every commit. The survey's debug line says
which was done (`remembered=`, `table=followed|walked|kept`).

**Catalogue discovery reads the filesystem's media index.** A scan walked
every provider root with each file's whole extent list, ten seconds after any
namespace commit, and the whole namespace again when a manual binding's file
was not under a root. A targeted rematch walked the namespace too. All three
read the index the filesystem keeps current from each commit's tree diff.

**A match downloads its artwork four at a time**, and stages it in the order
the provider gave.

**A provider's artwork options are kept for ten minutes**, so choosing one of
the options just listed does not ask the provider for the list again.

## 0.90.11: a catalogue write touches its own shards (experiment)

No wire, protocol, API or on-disk changes.

**A catalogue write encodes and claims the shards it touches.** Every write
copied the whole catalogue into its 64 shards, encoded and hashed all of
them, and claimed all of them again, which meant 65 control objects rewritten
on this node per write. It now finds the shards holding a key at which the
new catalogue differs from the one it started from, builds and encodes those,
and keeps the old manifest's object for the rest. Its claims name the root
and the shards that changed.

**Artwork types and media bindings are indexed once per catalogue
snapshot.** Serving one poster scanned every catalogue item for the image's
media type; a directory listing in the management API rebuilt the map from
media id to items.

**Claim release looks at a bounded stretch of claims per call.** It held the
claim store's lock, which every commit needs, while it looked at every claim.

**The mount journals a descriptor and its operation under one barrier.** A
create or mkdir synced the journal twice and a rename once per entry it
moved, each under the mount's global lock; the operation's sync covers the
descriptors written just before it. Reclaiming an unlinked inode looks its
path up where it scanned every path.

## 0.90.10: a match waits for no other node (experiment)

No wire, protocol, API or on-disk changes.

**A catalogue write no longer begins by converging with the peers.** Every
match, manual entry, artwork choice and item edit first ran the catalogue's
repair step, which offers the previous commit's shards to every node present
and waits for them. A write now only brings the catalogue to this node's own
head; offering control objects to the peers is maintenance's pass, as it
already was.

**Artwork is stored on this node first.** The images a match or an artwork
choice brings in were written as DATA with a second copy sought on another
node before the write went on, so each image crossed the link first. They are
written durably here, and prompt replication delivers the further copies.

**A match's debug line says where its time went**: the provider lookup, the
artwork downloads, the durability barrier and the commit.

On 0.90.9 a match took 3.5 and 8.6 seconds and an artwork choice 16, measured
on node-f.

## 0.90.9: the metadata editor's provider calls run side by side (experiment)

No wire, protocol, API or on-disk changes.

**Provider calls no longer queue behind one another.** A provider search, the
artwork options for a reference, the lookup a match makes and a release's
track list each held one lock across the call out to the provider. Several
matches sent together ran one at a time, and one slow answer held up every
other editor request on the node. The editor now has four sets of providers
and requests take them in turn. MusicBrainz requests still pass its shared
rate gate, one a second.

**The catalogue scanner reads this node's own head** when it checks whether
the namespace has changed, and asks no peer.

## 0.90.8: keyframe indexes survive a catalogue reload (experiment)

No wire, protocol, API or on-disk changes.

**A catalogue loaded from its root keeps its keyframe indexes.** Loading a
root copied the items and media profiles out of each shard and left the
keyframe index records behind. A node that reloaded its catalogue (after a
restart, or when another node's commit arrived) no longer had them, wrote its
next commit without them, and never claimed the index objects. They are
loaded with the rest.

**A catalogue commit's claims read only the shards that changed.** Listing
what a commit must claim loaded the old and the new catalogue in full, once
for this node's claims and once for the peers'. It decodes only the shards
the two roots do not share.

**A catalogue write does not re-read artwork this node already holds.** Each
newly referenced image was fetched whole to prove it existed, including one
stored a moment before.

## 0.90.7: a commit is not a storage change; refused writes are logged (experiment)

No wire, protocol, API or on-disk changes.

**A commit's claims are their own event.** Every commit raised a storage
event to wake maintenance for its claims. The availability service reads a
storage event as a change in what this node holds, so it made its roll-up
afresh after every commit and 0.90.6's carried roll-up never applied. Claims
now have an event of their own: maintenance wakes on it as before, and a
commit that stores nothing leaves the roll-up carried.

**The management API says in the journal why a write was refused.** A delete
answered 404 or 409, or a provider call answered 503, left nothing in the
journal: the reason went to the client only. A refused write, and any request
that fails here or upstream, is logged with its status, code and message
(`manage API DELETE ... status=409 ...`), at WARN for a 5xx.

## 0.90.6: availability and media information stop re-reading the namespace (experiment)

No wire, protocol, API or on-disk changes.

**The availability roll-up is carried to the next tree.** After each commit
the count of what this node holds beneath every tree node was made again from
the root, reading every node and asking about every extent. When nothing has
been gained or lost on the node since the last roll-up, only the tree has
moved: the subtrees the two trees share keep their counts and are not read.
A roll-up is still made afresh after a storage change, and every 64 carries.

**A tree is surveyed once.** A commit that arrived while a roll-up was still
due left the head marked as changed, and every maintenance wake then repeated
the survey of the peers for the tree already surveyed. The peers are asked
again when a new roll-up exists to ask about.

**Media information finds files through the media index.** Its lookup of a
file by media id, the request a match makes for a new file's profile, and the
prune that follows every metadata change each walked the whole namespace,
hashing every file's extent list. They ask the filesystem's index, which
follows the tree.

## 0.90.5: maintenance follows the tree from one head to the next (experiment)

No wire, protocol, API or on-disk changes.

**The maintenance inventory no longer walks the namespace after every
commit.** To know what is live, maintenance walked every entry of the
namespace, every extent list included, and sorted what it found; the release
horizon then walked every entry again and every tree node. All of it ran
after each commit, on every node. The filesystem now keeps a census of what
the namespace refers to, one item per reference, at the tree it was counted
at, and brings it to the next tree from what differs between the two: the
branch and leaf nodes only one tree holds, and the extents and extent spines
of the entries that changed. The release horizon is handed the census in
place of its own walks. The whole namespace is walked the first time, and
again if the census and the trees ever disagree, which is logged.

## 0.90.4: the mount and the media index follow a commit's changes (experiment)

No wire, protocol, API or on-disk changes.

**The mount applies what a commit changed.** After every commit, its own
included, the FUSE frontend walked the whole namespace, extents and all,
under its global lock before answering the next request. It now applies what
differs between the tree it last took and the tree now. The whole tree is
walked the first time, and again whenever an operation applied to the mount's
view was retired without being published (an operator skipping a blocked
operation), which is the case that walk exists to reconcile.

**A listing reads its directory.** The mount's `readdir`, the emptiness
checks of `rmdir` and of a rename onto a directory, and a rename's subtree
scan read the directory's own range of the path map, not every path in the
namespace.

**A lookup by media id costs the change, not the library.** The index from
media id to path was rebuilt by walking the whole namespace on the first miss
after any change, and a miss could ask the other nodes what the head was. It
now follows this node's own head, brought up to date from what differs
between two trees, and asks no peer. It keeps every path that holds a piece
of content: an id resolves while any copy remains and stops resolving when
the last one goes, where before an id for content no longer in the namespace
went on resolving until the next rebuild.

## 0.90.3: a catalogue write is made on this node alone (experiment)

No wire, protocol, API or on-disk changes.

**A catalogue write no longer waits for another node.** A match, a manual
entry, an artwork choice or an item edit read the head through a path that
could survey the other nodes, then copied each changed shard and the manifest
to them before committing. It now reads this node's own head and writes its
shards and manifest here. The other nodes are sent them with the commit's
claims, which the replicator now offers to every node present rather than
stopping at `dht.metadata_write_copies`, and the catalogue's convergence pass
offers them again. A node that reads a catalogue root before its shards
arrive fetches them from the node that holds them, as before.

`dht.metadata_write_copies` now governs only the copies a merge commit seeks
before it is accepted.

## 0.90.2: a commit's tree nodes are written on this node alone (experiment)

No wire, protocol, API or on-disk changes.

**The last wait on a peer inside a commit is gone.** 0.90.0 made a commit
local, but each namespace tree node the commit wrote was still copied to the
other node as it was written, one round trip per node: 0.5 to 2.1 seconds of
a commit whose other stages together took under 80 ms, measured on node-f.
A commit now writes its new nodes on the committing node only. The peers
receive them from the replicator's claims, or build them from the commit's
delta, as they already did.

**A commit's debug line says where its time went**: finding the head,
decoding it, applying the change, updating the tree, pruning conflicts,
encoding, claims and storing, each in milliseconds.

## 0.90.1: a catalogue conflict decided for the root in place is removed (experiment)

No wire, protocol, API or on-disk changes.

**A catalogue conflict could be reconciled for ever.** When two heads had
each moved the catalogue root, the merge kept one and recorded the other as a
conflict for the catalogue to merge in. Where merging the two gave back the
root already in place, the catalogue returned without committing, so the
conflict record stayed, and every maintenance pass loaded three whole
catalogues and merged them again: every five seconds or so, on both nodes,
from the first such conflict after 0.89.0. Deciding a conflict for the root
in place is now a commit that removes it.

**The same catalogue root set on two heads takes the later setting's dot.**
The merge took the greater of the two dots, which follows the authors' ids,
not the order of events. A decision made by the author with the lesser id
could then be taken for no decision when merged with a head still carrying
the conflict, and the conflict came back.

## 0.90.0: a commit is made on the node that receives it (experiment)

No wire, protocol or on-disk format changes, and no API route or payload
changes. One behaviour that clients can observe changes: see the first item.

**A namespace change no longer waits for another node.** A commit used to
survey the other nodes' heads, place its claims on them, store the commit on
them and collect their acceptance before answering, all under the lock that
serialises commits: two to three seconds each across a slow link, one at a
time. A commit is now made on the committing node alone. It claims what it
refers to on that node, stores and accepts the commit there, and answers. A
replicator then delivers the claims and the head to every node present, in
order, with no caller waiting; what it cannot deliver, repair does. A node
with several heads extends the one carrying its own latest change and the
merge follows in the background.

What a client can see: a write answered by one node is visible on that node
at once, and on another node when it arrives there, typically within a round
trip. That covers everything the metadata commit carries: MachaDFS changes,
catalogue edits (the catalogue's root travels in the commit) and torrent job
requests. A client that writes through one node and reads through another
straight afterwards may read the earlier state. Two nodes that change the
same path before either has the other's commit both succeed, and the merge
keeps the later one and records the other as a conflict, as it does after a
partition. Account sessions, sign-in and playback sessions are not in the
namespace and are unchanged.

**Lookups read the tree.** The filesystem kept an index of every path in
the namespace, rebuilt by walking the whole tree after each commit and
consulted by every stat, listing and path resolution. It is gone. A stat
reads the path to one leaf; a listing reads the directory and steps over each
child directory's contents in one descent; an emptiness check stops at the
first entry it finds. A canonically-equivalent spelling of a name (macOS) is
matched one component at a time against the directory that would hold it.

**A tree update reads and writes the path it changes.** Applying a commit
listed every leaf of the namespace tree and rebuilt the whole spine above
them, on the author and again on every node that received the commit. It
now reads the path to the leaves its changes fall in, cuts those again and
regroups the nodes above only until the groups fall on old boundaries. An
entry that does not change is copied as its leaf holds it, so a neighbour's
extent list is neither read nor rebuilt. The root is the one a full build
reaches.

**Telling two trees apart reads only where they differ**, so a merge of two
heads costs what differs between them and the depth of the tree.

**Management writes are no longer serialised behind one lock.** Deletes,
renames and matches sent together run together, and namespace changes among
them share commits.

## 0.89.1: bulk namespace changes share commits; claims stop asking about what is not there (experiment)

No wire, protocol, API or on-disk changes.

**Namespace operations that arrive together are committed together.** Each
unlink, rename, mkdir or attribute change was its own metadata commit, and
commits run one at a time, each waiting on the other node: 34 deletes sent
at once answered after 12 to 76 seconds. Operations that arrive while a
commit is in flight now wait in a queue, and whoever commits next takes
every waiting operation into one commit. One that cannot apply (a path that
is not there) is undone within that commit and fails alone. Batches with a
mutation identity (the mount's journalled operations) are unchanged.

**A commit no longer asks about objects no node present holds.** The claim
step before a commit scans once for who holds each object. For an object
the scan found on no node, it then tried to fetch it and asked each node
again, one object at a time: two round trips per object. A change to files
whose 212 extents live only on a node that is away took 51 seconds. Such an
object is now reported unheld after the scan and nothing more is asked.

**A commit claims the extent lists it wrote, not its neighbours'.** When a
namespace tree leaf changed, the commit claimed the extent list of every
file in that leaf, changed or not: about 280 objects for a one-file delete
in a large directory. It now claims only the lists the leaf's counterpart
did not already name.

## 0.89.0: two heads merge from what they hold (experiment)

A reconciliation no longer needs the common ancestor of the heads it joins,
so history no longer decides whether a merge can be made. Each namespace
entry says which mutation wrote it, each head says which mutations it has
incorporated, and that is enough to tell an entry removed on one side from
one the other never saw, and a newer value from a concurrent one. A node
returning after any length of absence merges exactly.

**Formats (breaking; upgrade every node).** An entry written from now on
carries a provenance (an identity, the dot of its last change and the dot of
when it came to be at its path) behind a bit in its type byte, which an
older build refuses. Entries written before stay byte for byte as they are:
nothing is rewritten for the upgrade. A head carries a legacy clock and the
catalogue root's dot in the new snapshot forms SM17 (tree) and SM18 (map);
DLT10 carries them and an append's dot in a delta. A conflict record notes
which alternative is in place.

**Wire.** The cluster protocol version is 23: a 0.89 node and an older one
refuse each other at the handshake, so a node being upgraded stands alone
until its peers are upgraded too, and then they merge.

**On disk.** `<state_path>/metadata/set-aside.meta` records when a head was
set aside. `checkpoint-proof.meta` is no longer read or written.

**The merge.**
- Present on one head only: removed if the other head has incorporated the
  mutations that named and last changed it, kept if it has not. Changed on
  one side and removed on the other: the change is kept.
- Different on both: the value the other head has already seen loses. If
  neither has seen the other's, the change is concurrent: the later
  modification time is installed and both are kept in a conflict record.
  The same content written twice is no conflict.
- A file renamed on one side and changed on the other is one file, at the
  new name, with the change. Two renames of one file keep the later name.
- A directory removed on one side comes back for an entry the other put
  under it; a directory with entries under it wins a clash with a file.
- An entry from before provenance is judged by the legacy clock: removed
  only when the other head has every mutation that could have written it.
  A node that was away with writes nobody saw therefore loses none of
  them; files removed elsewhere in that time can reappear from it.
- The catalogue root follows its own dot. Two concurrent roots leave one in
  place; the catalogue merges the other in when this node's history still
  holds their common ancestor.
- A merge mints no dots and reads nothing but the two heads, so every
  reconciler computes the same record.

**Conflicts (API).** A conflict from this merge has the later value in
place, where a conflict from the three-way merge left the common ancestor in
place. `GET /api/v1/manage/metadata/conflicts` gains `installed` on each
item: `left` (the left alternative is what the namespace holds) or `base`
(a record made before this release). `base` is null on new records.
Resolving with `choice=base` on such a record removes the path, as it did
for a conflict whose ancestor was absent. A decision is a change of the
subject, so a head that has not seen it does not bring the conflict back.

**History is each node's own.** A node re-roots its history at its head once
it holds one head and the history has passed its thresholds, asking no other
node. A head a peer still holds from before is recognised as an ancestor by
its clock. The cluster-wide checkpoint round and its two RPCs are gone.

**A head set aside does not stay for ever.** A head whose namespace no node
present can supply is still set aside until the membership changes; one set
aside for `maintenance.garbage_grace_ms` is dropped, since whatever held its
content is not coming back.

**Removed.** The three-way merge, and `macha-metadata-repair`'s
`--plan/--stage/--accept-causal-merge` and `--plan/--stage/--accept-conflict-merge`
modes, which joined by hand two heads with no common ancestor. The tool
still reports heads, diffs them and moves acceptance certificates.

**Fixed.** On a tree-backed namespace a standing conflict was judged against
an empty map by the next mutation, which dropped records still undecided and
kept decided ones whose ancestor was absent. Conflicts are now read from the
namespace as the mutation leaves it.

## 0.88.0: a node carries on when another never returns (experiment)

Any node may disappear at any time and may never come back. Writes and
deletes now proceed with the nodes that are present, reclamation and merging
wait for no absent node, and a node that is gone for good is forgotten. The
design and the audits behind it are in
`TODO/archive/2026-10-05-absent-node-tolerance-design.md` and `TODO/archive/absent-node-audit/`.

**Configuration (breaking).** `dht.min_write_replicas` is now
`dht.write_copies` and `dht.metadata_min_write_replicas` is
`dht.metadata_write_copies`; the old names, the legacy `dht.metadata_replicas`
and their command-line flags are refused as unknown. They are the copies
*sought* before a write returns, never a condition of it. Nodes configured
differently share one namespace. `maintenance.garbage_grace_ms` defaults to
30 days and is the absence horizon described below.

**Mixed versions.** An acceptance certificate now records how many nodes
held the commit when it was accepted. A 0.87 node refuses a certificate
whose count differs from its configured floor, so upgrade every node; do not
run 0.87 and 0.88 together for longer than the upgrade takes.

**On disk.** The known-node roster is written as v4 (each entry gains when
this node last heard of it); an older build cannot read it. Two new files,
`<state_path>/retention/unreferenced-data.bin` and
`unreferenced-control.bin`, record when this node first saw each object it
holds unreferenced. `<state_path>/metadata/author.meta` replaces
`mutation-sequence.meta`.

**One author's mutations form a chain.** A node authors under its node id
and a sequence. If the head it is about to extend lacks a mutation it had
accepted (state restored from an older copy), or its head set was replaced
(a recovery from the cache seed, a re-root), or its author record is gone
while a head shows it authored before, it takes a new author id and starts
again at 1 rather than reuse a sequence. Claim release and, later, the
merge rely on a clock entry meaning "every mutation of that author up to
here".

**Writes are accepted on the nodes present.** A metadata commit, a merge
commit, a namespace tree node, a catalogue shard or manifest and a retention
claim are valid once the committing node holds them. Further copies go to
the nodes present and are owed to the rest. A lone node, or the survivor of
any number of losses, keeps reading and writing; what it writes alone exists
on it alone until a peer is present. A DATA write returns on the copies that
landed once no further node can take one promptly. One refusal remains: a
commit that brings new bytes into the namespace is refused when no node
present holds them (`DATA object is held by no node present before metadata
publication`), since the writer still has them and puts them again. A
rename, chmod or append to a file whose older extents live on an absent
node commits.

**A stalled peer costs one commit, once.** A peer that makes no progress on
a commit call for `dht.write_stall_ms` is not waited for and is not asked
again for `network.dead_after_ms`. The acceptance certificate is sent to
peers only after the committing node has accepted the commit itself.

**Reclamation waits on this node's clock, not on other nodes.** The three
destructive gates read only this node's own head. The requirements that
every known node be reachable and that metadata be stable are gone, and so
are the retention baseline and its participant roster. An object's bytes go
only once this node has itself seen the object unreferenced and unclaimed
for `maintenance.garbage_grace_ms`, counted from its own first sighting and
kept across restarts, so a node back from a long absence removes nothing
before its own grace has run. The cost, stated plainly: if an object is
deleted on one side of a separation and still used on the other, and the
separation outlasts the horizon, the merged file may have extents nobody
holds; the availability survey reports it incomplete.

**A node unheard of for the horizon is forgotten**, on each node
independently and never sooner than twice `network.dead_after_ms`. Gossip
that old does not teach it back; its own connection does. A metadata
generation advertised only by a node that has gone stops holding caches and
gates open. Metadata repair no longer waits on a node known only through
gossip.

**A merge that cannot be made never stops a node.** A second accepted head
with no known ancestor in common with this node's own, or whose content no
node present can supply, is set aside until the membership changes. Reads
serve the node's own head, writes extend it and release follows it. Policy
values and conflict records changed on both branches join to one answer
instead of failing the merge.

**Parked work retries by itself.** A FUSE publication parked after its retry
budget is tried again, with a fresh budget, whenever membership changes or a
storage backend comes or goes. A torrent request pinned to a node the
cluster has forgotten may be claimed by any node.

**API.**
- `cluster.metadata_availability` is `writable` whenever the node has a
  head; it is never `read-only` for lack of peers.
  `cluster.metadata_min_write_replicas` and `metadata_quorum_required` keep
  their names and carry `dht.metadata_write_copies`.
- New `diagnostics.metadata` fields: `head_holders` and
  `head_holders_present` (how many of the nodes present held the current
  head at the last repair pass, and how many were present), and
  `heads_set_aside`.
- `metadata_unavailable` (ingest, catalogue, torrents, conflicts) is no
  longer answered for a missing peer. It remains for a node with no usable
  namespace yet, and for an ingest whose bytes no node present holds.
  On the torrent routes its `error.scope` is `node`, where it was `cluster`
  with `alternative_may_succeed` false: another node may take the request.
- The media profile routes answer `404 media_engine_unavailable` on a node
  with no media engine, rather than the node crashing.

**Fixed along the way.** The control collector keeps every node of the
accepted namespace tree whether or not anything claims it. A reconciliation's
merge commit claims the tree nodes and conflict alternatives it introduces.
A pin check in the torrent coordinator iterated two temporary membership
lists.

**Not in this release.** A node returning after more than the absence
horizon holds a head with no known ancestor here, which is set aside rather
than merged; merging it exactly needs the namespace format change planned
next. History truncation still requires every known node to agree, which now
resolves itself once an absent node is forgotten.

## 0.87.3: a peer that answered is not declared dead by a late reader (experiment)

No wire, protocol, API or on-disk changes.

**The liveness check aborted a route whose ping had been answered.** The
health pass tested a probe's deadline before it looked at whether the
reply had arrived, so a pass that ran late (a slow dial for another peer,
a starved thread) closed a healthy route and failed every call pending on
it with `peer channel closed`. An answered ping is now read however late;
the deadline is for a peer that has not answered. An attempt's budget
starts when its ping is placed, not when the pass began.

**Tests.** Each test case's cluster key is derived from the runner's salt
and the case index, so two test runs on one machine, which can share a
port block, can no longer join each other's clusters.

## 0.87.2: a session or account change is not dropped on a busy moment (experiment)

No wire, protocol, API or on-disk changes.

**A revoked session could stay valid on other nodes for a gossip
interval.** Minting or revoking a session, and changing the user table,
push the change to every peer as a notification. That push took the RPC
client's route table only if it was free at that instant, and otherwise
sent nothing; the gossip loop was the only other delivery, on
`network.telemetry_interval_ms` (10 s by default). The push now waits for
the route table (a short in-memory lock; it still never dials and never
waits on a peer), and a push that could not be queued for every peer wakes
the gossip loop, which retries at its one-second floor instead of a tick
later.

## 0.87.1: a reconciliation says where its time went (experiment)

No wire, protocol, API or on-disk changes.

The `metadata histories reconciled` log line gains `materialise_ms`,
`merge_ms`, `tree_ms`, `encode_ms` and `publish_ms`: the stages of the time
a reconciliation holds its lock.

## 0.87.0: a merge commit is published as a delta (experiment)

No wire, protocol, API or on-disk format changes: the delta is the form
ordinary commits already use, and a replica that cannot apply one is sent
the full record as before.

**A tree merge is published as what it changed.** A merge commit of a
tree-backed namespace went to the peer as a full record (2 MB with the
live library's 34,000 tombstones), which took 3 to 12 seconds over the
link between the nodes and was nearly all of the time a reconciliation
held its lock at 0.85.0. The tree merge now applies onto the primary
parent's tree, and its changes are the commit's delta. The reconcile log
line says `history_body=delta` and its size.

## 0.86.0: a release's tracks, and what is pacing repair (experiment)

No wire, protocol or on-disk changes. Two additions to what the API sends.

**A MusicBrainz release's tracks.**
`GET /api/v1/manage/providers/musicbrainz/releases/{mbid}/tracks` (manager
role) answers `{"status":"ok","tracks":[...]}`, each track with
`disc_number`, `track_number`, `title` (the track's title on that release),
`length_ms` and `recording_id`, in the release's own order; every field but
`title` may be null. It shares the node's one-request-a-second MusicBrainz
gate, where a request waits its turn. See `docs/management.md`.

**Whether repair is being paced.** Each node's status gains
`diagnostics.repair.paced_by`, the higher classes active at the latest
maintenance pass (`playback`, `mounted_filesystem`, `loader`,
`peer_playback`), and `pace`: `paced` while any is, otherwise `running`,
`settling`, `awaiting_credit` or `unknown`. See `docs/operations.md`.

**The durability batch window is passed from the root** as a constructor
parameter (500 ms, as before); it has no configuration key.

## 0.85.0: reconciliation merges trees by what differs (experiment)

No wire, protocol, API or on-disk changes; a merge commit is the commit
0.84.1 would make, so nodes on either version reconcile to the same head.

**A two-head reconciliation costs what the branches changed.** It
materialised the whole namespace three times, merged it path by path and
rebuilt the tree, all under the reconciliation lock, on whichever thread
first read past the cache: tens of seconds on a Pi, during which no commit
on that node could proceed (a shutdown under load waited 54 s behind two
of them and was killed). It now diffs the two branches' trees against
their ancestor, runs the same merge rules over the paths that differ, and
applies the result to one branch's tree. At the live library's size (8,700
paths, 900,000 extents) the benchmark
`baseline/test_baseline_reconcile_materialised_against_tree` times the two
side by side.

**A namespace update reads only where it changes.**
`update_namespace_tree` read every leaf of the tree to find its place, and
every leaf between two distant changes. It now reads the branch nodes and
the leaves its changes fall in, which every commit to a tree-backed
namespace gains from.

**Rename detection scans only removed sources** in the path-wise merge,
which was quadratic in the namespace.

**A pause or cancel accepted late in an import stands.** An ingest worker
inside the final rename of its copy wrote its own view of the job back
afterwards, so a job answered as paused or cancelled went on to be
catalogued. The worker's progress is now recorded under the newer state.

**Tests.** The suites are consolidated onto components tested against
fakes at their constructor seams, with stepped time where code decides by
elapsed time (`TimeSource`, `ClusterNode`, `StartupStallGate`,
telemetry's `Now`): 725 cases became 499.

## 0.84.1: reconciliation is timed (experiment)

No wire, protocol, API or on-disk changes.

**How long a reconciliation holds the lock.** Merging two metadata heads
records `metadata.reconcile_us` (the merge, its commit and the work under
`reconciliation_mutex_`) and its log line gains `ms=`; a caller that waits
for the lock to reconcile or to read the result records
`metadata.reconcile_wait_us`. Instrumentation for the shutdown stall found
under load at 0.84.0, where a background reader's reconciliation held a
FUSE commit for 54 s.

## 0.84.0: availability is the last known answer, not `unknown` (experiment)

No wire format or protocol changes. New on-disk file
`<state_path>/availability/last-survey.bin`; 0.83.0 ignores it, so either
node can go back by reinstalling.

**A node answers from its last survey.** Each survey's path table is kept
on disk and read back at startup, so the files resource, catalogue items
and the playback media listing answer straight away after a restart instead
of reporting `unknown` until the presence index has filled and a survey
has run. A survey that cannot ask a peer takes each undecided file's counts
from the last survey that decided them, matched by content identity, never
lowering a count of unavailable extents found now. `unknown` is left for
files no survey has decided. The response shape is unchanged.

## 0.83.0: every catalogue item says how much of it can be played (experiment)

No wire format, protocol or on-disk format changes; either node can go
back to 0.82.0 by reinstalling it.

**`availability` on every catalogue item.** Wherever an item is returned
(`GET /api/v1/catalogue/items`, `/items/{id}`, `/search`, and the replies
to `PUT` and `PATCH`) it carries `availability`: `complete`, `partial`,
`unavailable` or `unknown`. An item with files takes the best of its
files, since any one can be played. A show, season, artist or album is
judged over the items beneath it that have files, and carries
`availability_members` (`total`, `complete`, `partial`, `unavailable`,
`unknown`) so a client can say "7 of 10" without another request; it is
`null` on an item that is not a set. One lookup per item, from the last
survey; a response never waits. See [Files and availability](docs/files.md).

**`unavailable` joins the codes everywhere.** The files resource and
`GET /api/v1/playback/media` now answer `unavailable` when no extent of a
file is held by a reachable node; in 0.82.0 that read `partial`.

**The survey no longer repeats itself.** On the live library 0.82.0
re-surveyed about every thirty seconds, because one node's storage grows
all the time while something is unavailable. A growing peer is now asked
again at no more than a twentieth of the pass's time; a peer that could
not answer is tried with one tree node before a whole descent; and a
roll-up after this node merely gained something asks nobody.

**The first survey after a restart waits for the presence index.** A
roll-up that began while the index was still filling read the disk once
per extent and took four minutes on a large store; it now starts when the
index is ready and takes seconds.

## 0.82.0: what the cluster holds, by Merkle descent (experiment)

The object ledger experiment's first consumer. One new cluster message
(`tree_holdings`); no on-disk format changes. A node on 0.82.0 asks only
peers that advertise 0.82.0 or later, so nodes may be upgraded one at a
time, and either can go back to 0.81.0 by reinstalling it.

**Every file says how much of it the reachable cluster holds.** Each node
keeps, per node of the namespace tree, how many extents lie beneath it and
how many it holds, and nodes compare by tree node id from the root down: a
subtree a peer holds whole is settled by its id, only partial subtrees are
descended, and no extent id is sent. The result is the set of extents no
reachable node holds.

**A files resource**, readable by any signed-in viewer:
`GET /api/v1/files/<path>` is a file, or a directory with its entries, and
`GET /api/v1/files?hash=macha:<id>` the files with that content. Each
carries `extents`, `extents_local`, `extents_unavailable`,
`extents_unknown`, `availability` (`complete`, `partial`, `unknown`),
`surveyed_generation` and `surveyed_unix_ms`; a directory sums what is
beneath it. `GET /api/v1/playback/media` carries the same seven fields on
each media. These are facts: playback of a `partial` file is not refused.
See [Files and availability](docs/files.md).

**Repair no longer retries what nobody can supply.** An extent the survey
found on no reachable node is passed over by repair's pull pass, without a
fetch and without the "cannot source" warning. The survey asks again when
the membership changes, a peer's storage shrinks, or a peer's storage grows
while something is unavailable; once an extent is found, repair pulls it.

**Two nodes writing at once no longer wait on each other.** A node kept
one of its background DATA slots while it sent an extent to a peer or
fetched one from it, and the peer needed one of its own to serve it. With
both nodes importing or repairing toward each other, every slot was held
by a transfer waiting on the other node, and nothing moved until the
120-second no-progress timeout: writes through the mount stalled for
minutes or failed. A slot is now held only for work on the node's own
disk; a transfer to or from a peer is admitted by the peer.

Also fixed: a write whose accounting marker could not be written kept its
space reservation until restart; an RPC session being closed read its
writer thread's handle while the session's own thread could be setting it.

Inside, unchanged in behaviour: the catalogue asks the ledger, not the
claim store, whether a staged object is claimed; object stores count their
losses, so anything derived from what a store held can tell it has been
overtaken.

## 0.81.0: S: every lock checked by the compiler (experiment)

The object ledger experiment's final sweep, begun. No wire format, protocol
or on-disk format changes; either node can go back to 0.80.0 (or earlier)
by reinstalling it.

Every lock in the server is now a type the compiler checks: state a lock
protects cannot be touched without it, and each lock held across disk or
network I/O is marked as one. The check found these faults, now fixed:

- **A write could wait for the wrong pack file to reach disk.** While one
  write appended to a pack, another could start a new pack; a write, a
  removal or a re-affirmation that had just appended then waited on the
  new file rather than the one holding its record.
- **A configuration reload could race the work it reconfigures**: playback
  limits and timeouts, torrent admission, ingest source roots and copy
  sizes, the staging limit and the scanner's providers were read while a
  reload replaced them.
- **Status could read the hydration worker while a reload stopped it.**
- **A file being written logged its path while a rename changed it.**
- A node learning of itself from a peer, and a failed startup's error
  message, were each read outside the lock that guards them.

## 0.80.0: T5: contracts say what they wait on (experiment)

The object ledger experiment's T5, completed. No wire format, protocol or
on-disk format changes; either node can go back to 0.79.0 (or earlier) by
reinstalling it.

**Metadata reads on the viewer path no longer wait behind a peer's commit.**
Reading the current metadata snapshot (what FUSE and the HTTP API use)
could wait for a commit's heads file to reach disk; it now waits on
nothing.

**Claim checks no longer wait on the DATA disk.** Pruning old claim
records checked whether each object was still stored while holding the
lock every claim read takes, so a peer's remove request, rebalancing and
publication could wait on DATA I/O; the check now runs without the lock.

**Object presence recovers from a failed startup walk.** If listing a
store's objects at startup failed, presence checks went to the disk for as
long as the node ran; the listing is now retried, backing off to five
minutes. A presence check no longer deletes an empty object file; reads
and the accounting scan still prune them.

**A local write that fails after its file is in place** no longer removes
that file's old name or releases its space reservation twice.

Inside, unchanged in behaviour: the metadata replica is built with the
function that applies namespace changes, so it can no longer be left
holding one from a component that has stopped; the filesystem is given the
node's configuration, id and membership rather than the node; every
storage, claim, ledger, metadata and horizon contract declares what each
operation waits on and who may call it.

## 0.79.0: T5: accounts are their own part (experiment)

The object ledger experiment's T5, continued. No wire format, protocol or
on-disk format changes; either node can go back to 0.78.0 (or earlier) by
reinstalling it.

**Account gossip runs on its own schedule.** The user table and sessions
are still pushed to peers at once when they change; the periodic backstop
now runs on its own thread at the telemetry cadence and on topology
changes, so a peer that joins learns the table promptly, rather than on the
telemetry thread.

Inside, unchanged in behaviour: the user table, sessions, their gossip and
the first-account creation on a founding node belong to an Accounts part
the node's root builds; Status, the session and users APIs and request
authentication use it.

## 0.78.0: T5: the root owns local state; the node is the control plane (experiment)

The object ledger experiment's T5, continued. No wire format, protocol or
on-disk format changes; either node can go back to 0.77.0 (or earlier) by
reinstalling it.

**A restarting node answers metadata requests once all its local state has
recovered**, as it already did storage requests: local state is recovered
in one step (the DATA pool alongside the control store, cache, retention
claims and replica) and the metadata and storage servers are built from it
together. Until then peers get "<message> is not available on this node",
which writers treat as metadata not ready and retry.

Inside, unchanged in behaviour: the node's root builds local state and the
servers after the control plane is online and hands them to the services;
the node keeps identity, transport, membership, accounts, telemetry and
connectivity. Status reports the same startup fields from the root's record
of recovery.

## 0.77.0: T5: the replica and the stores are served by their own parts (experiment)

The object ledger experiment's T5, continued. No wire format, protocol or
on-disk format changes; either node can go back to 0.76.0 or 0.75.0 by
reinstalling it.

**A restarting node answers storage requests once all its local state has
recovered.** Peers' DATA and CONTROL object requests were answered plane by
plane as each recovered; they are now answered once the DATA pool, control
store, cache and retention claims have all recovered. Until then a peer
gets "<message> is not available on this node", which it treats as it
treated "still recovering", except that a durability barrier then retries
later instead of probing at once. Metadata requests are answered from the
moment the replica recovers, as before.

Inside, unchanged in behaviour: the metadata replica's serving side
(handlers, commit acceptance, history checkpoints, the identity-reset
preload) and the stores' serving side (handlers and the periodic refresh of
their advertised figures) are their own parts, built from the node's
recovered state.

## 0.76.0: T5: the node's parts move into the root (experiment)

The object ledger experiment's T5 so far: parts that lived inside the node
are now built, owned and stopped by the node's root, and handed to whoever
uses them. No wire format, protocol or on-disk format changes; either node
can go back to 0.75.0 by reinstalling it. Running mid-restructure, to see
the shape working on hardware.

**A subsystem reports `starting` until its first attempt decides.** Status
`subsystems[].state` read `unavailable` before the supervisor had tried a
subsystem, the same as one that declined, so the two could not be told
apart. `unavailable` now always means decided: no plugin, or not enabled on
this node. (Clients told on 2026-10-02.)

**A torrent subsystem rebuilt after a fault can no longer be called after
its manager is freed.** Peers' job requests reached the torrent manager
through a handler copied under a lock and called outside it; one in flight
during a rebuild ran against freed memory. Job requests now go through the
node's message routes, and unbinding a route waits for any call in flight.

**A storage or metadata change no longer waits for the pass's deadline to
be noticed.** The maintenance pass's wake could be lost when an event
landed between its check and its wait.

**Peers asking for something a node does not answer get "<message> is not
available on this node".** This replaces the fixed texts for the legacy
metadata RPCs and for job requests on a node without that capability.

Inside, unchanged in behaviour: the DATA arbiter, the memory ledger, the
transcode rate book and the activity clocks are built and stopped by the
root (stopped just before the node, as before); node events (storage,
metadata, topology) are counted, and the maintenance pass turns them into
work; Status reads the node it is built with and is handed everything else
per request; inbound requests dispatch through a route table each part
binds; opportunistic local copies of fetched objects belong to the store;
node identity is a value the root builds; local-state figures are
advertised to the control plane. Every code comment was cut to describe
the code as it is.

## 0.75.0: The object ledger experiment through T4, and T5's first step (experiment)

The object ledger experiment's first deploy since 0.74.0 (T0): its steps T1
to T4 and the first of T5's, judged in-process until now, and two FUSE
fixes. No API, wire format, protocol or on-disk format changes; either node
can go back to 0.74.0 by reinstalling it.

**A node stops cleanly while an fsync waits for its data.** An fsync waits,
with no deadline once started, for its data to be published to the
cluster. On a stopping node that publication can never finish, the mount
cannot exit with the fsync outstanding, and the stop waited until systemd
killed the process (2 of 6 restarts under load on 2026-10-01). The stop now
ends those waits first: the fsync returns EIO, and the data, already
journalled, publishes after the restart.

**The FUSE publication writer cap holds.** The cap on publications open at
once (what keeps the retained-memory ledger from deadlocking against
itself) was read when a file was selected and taken when its publication
opened, under different locks, so several workers could each open one and
pass it. A worker now reserves its slot at selection.

**The node's services are one composition root.** Everything built once
local state recovers is constructed in dependency order and stopped in
reverse: hydration now starts before the plugins that use it; maintenance
stops first among the consumers; the HTTP server stops before the services
it routes into; the plugins, torrent coordinator and cluster job view still
stop first, while the node still takes their writes, and then outbound
calls are cancelled; the service's stop runs once.

Inside, unchanged in behaviour (decision traces identical at every step):
the object ledger (horizons, gates, claims, predicate queries), the horizon
builder, the metadata contract, the catalogue's repair split out of the
maintenance inventory, a resumable namespace walk, and
`macha-metadata-dump --entries-check`.

## 0.74.0: The node measures itself to a local file (experiment)

The object ledger experiment's first version (T0 in
`TODO/archive/2026-09-29-object-ledger-implementation-plan.md`): the code of 0.73.2
with observation added and nothing else changed. Every node appends one
JSON line a minute to `<state_path>/observation/observations.jsonl`
(rotated to `.1` at 64 MiB): latency histograms and counters for what moved
in that minute, and gauges sampled at its end. One-off events -- process
start, services ready, the first moment every known node is reachable with
metadata stable, backends going offline and coming back, shutdown -- are
written as they are drained, each with its own time.

What is measured: the claim walk's cost per object, the GC sweep's cost per
object and its release rates, inventory and release-horizon builds, repair
steps and bytes split by whether a higher class was active, the DATA
retention barrier (the claim a quantum commit waits on), every HTTP
handler's latency by route, playback session creation, start, update and
first fragment, fast-path seeks, resident memory, FUSE publication
progress, and startup, recovery and shutdown times.

Nothing here reaches a response body. The one visible difference is that
Status `threads` lists the recorder's supervised thread, `observation`.

## 0.73.2: The torrent listing no longer waits on a peer (development)

`GET /api/v1/torrents/jobs` took 0.6-1.7 s on node-f while `/torrents/status`
and `/torrents/nodes` answered in under a millisecond. Stack traces taken
during the request showed the HTTP thread in a metadata read surveying the
peers' accepted heads over the WAN: the torrent coordinator listed requests
from a snapshot refresh, and that refresh is taken whenever any peer has
announced a newer generation -- nearly always, with torrents committing
progress on both nodes.

The listing and single-request lookups now read the snapshot this node
already holds in memory, as catalogue reads do; bringing it up to date is
background convergence's job. A node's own commit is installed in memory
before the commit returns, so an add is still listed at once. The exception,
accepted deliberately: a commit that lands while another node's concurrent
commit leaves more than one accepted head appears after the next background
convergence rather than immediately. The coordinator's own passes still
refresh.

## 0.73.1: Repair sends several objects at once and keeps its place (development)

Built and run from a working tree; no commit carries this number. Its code is in git with 0.73.2 (`efa9c21`).

On 0.73.0 with `idle_bandwidth_fraction: 0.9`, node-c moved ~500 KB/s to
node-f with full credit, no credit stops and a link that carried at least
2.8 MB/s. Two causes:

**One push was in flight at a time.** Each waited for a WAN round trip and
node-f's durable write, about 0.35 s an object, and most objects are small
(the 3 minutes measured averaged ~177 KB). A step now plans its sends --
reading each source and charging its credit as before -- and puts them all
in flight at once, up to 8 objects and two extents of payload a batch (one
larger object alone), settling each object from its own answers. A failed
send leaves its object to the next step. The bandwidth estimate takes one
sample per batch, since its sends shared the link.

**The pass kept starting again.** Every new live-set generation, which is
every metadata commit, sent both repair cursors back to the start, and so
did every restart. With `have_valid_objects` each object passed again is a
full read on the peer: after the restart for `idle_bandwidth_fraction`,
node-c re-read the ~2,900 objects already on node-f (node-f's disk reading
~10 MB/s) for four minutes before sending anything new. Positions now
survive a new generation, and a pass the live set changed under is followed
by another at once, so nothing that became live behind a cursor is missed.
The push pass's position is saved to
`<state_path>/repair/push-position` (at most every 30 s, at the end of each
pass, and at stop) and resumed after a restart by skipping that many objects
by index.

## 0.73.0: Repair uses the link it has; nodes report their traffic by class (development)

Built and run from a working tree; no commit carries this number. Its code is in git with 0.73.2 (`efa9c21`).

On 0.72.1 with `idle_bandwidth_fraction: 0.5`, node-c's repair moved about
10 KB/s to node-f over a path measured at 1.3 MB/s. In 185 s it ran 24 steps,
pushed 24 objects (mostly 16-100 KB), and stopped for credit after every one.
Two causes fed each other, and a third cost was in the probes:

**A push is charged what it sends.** 0.72.0 checked each push against a full
extent before reading the object. With credit capped at one extent, any push
left too little for the next, so a step moved one object and waited for a
refill. A push now reads the object and checks its real size. A pull is
still charged an extent, since its size is not known until it arrives.

**The bandwidth estimate measures bandwidth.** It averaged bytes over elapsed
time for every repair and fetch transfer, so a 30 KB push -- a WAN round trip
and node-f's disk write -- counted as a 20 KB/s link, and repair's credit, a
fraction of the estimate, followed it down. Only transfers of at least half
an extent are now measured.

**Presence is probed a window at a time.** The push phase asked a peer about
one object per round trip (~90 ms on the WAN) and at most 16 a step. It now
takes up to 64 objects at a time and asks each peer about them in
`have_valid_objects` requests of up to 16, all in flight at once. The peer
answers each the way `have_object` answers one -- read, decrypt, hash -- so a
corrupt copy still counts as missing and is replaced. A peer that does not
know the message is probed one object at a time as before. (New wire message
47, reply 123; no protocol bump.)

**A peer's viewers pace repair.** When another node reports foreground or
read-ahead cluster traffic, repair takes its weighted turns (`repair_weight`
against `foreground_weight`) as it does for this node's own viewers. On
2026-09-29 a viewer on node-f transcoding from extents pulled over its 1.3 MB/s
link shared that link with repair's pushes from node-c, and node-c's pacer
could not see it. Paced, never stopped: a copy not restored now makes a later
viewer wait.

**Nodes report their cluster traffic by class.** Each channel counts every
sealed frame it sends and receives, overhead included, by frame class. Each
node publishes the totals and the rate over its last telemetry interval
(telemetry field 44).

API addition (announce to Core and every client):
- `GET /api/v1/status`: `nodes[].traffic` is `{as_of_unix_ms, window_ms,
  classes: [{class, in_bytes, out_bytes, in_bytes_per_s, out_bytes_per_s}]}`
  or `null` when the node did not report it. `class` is one of `control`,
  `foreground`, `read_ahead`, `speculative`, `loader` (the set may grow).
  `window_ms` and the rates are `null` on a node's first sample after start.
  Only Macha's traffic between nodes; HTTP to clients is not in it.

## 0.72.1: Held retention claims no longer spend repair's credit (development)

Built and run from a working tree; no commit carries this number. Its code is in git with 0.73.2 (`efa9c21`).

Deployed with `idle_bandwidth_fraction: 0.5`, 0.72.0 still moved no bytes on
either node, with the credit at 0. The retention-claim walk, which runs ahead
of each repair step, charged an extent of credit for every claim it examined,
because `ensure_local()` answers true for "already here" as well as
"restored". It also read each claimed object back in full to decide that. So
claims already on disk spent all the credit before any transfer could use it.
Presence is now an index lookup and costs nothing. Only a missing claimed
object, which may be fetched, needs an extent of credit; without it the walk
stops at that claim and resumes there. The walk examines up to 16 claims per
class per step, up from 2, and repair is not called quiescent while the walk
has claims left in its cycle. Before, a step that found nothing to move could
put repair to sleep until the next event while a missing claimed object still
lay ahead of the walk's cursor.

A repair step no longer rebuilds the maintenance inventory while metadata
convergence is unfinished; it works from the previous inventory until then.
The rebuild runs the catalogue's own repair, which the maintenance pass holds
back until metadata is ready. Since 0.72.0 ran a step on every pass, that
refreshed the catalogue ahead of the convergence it depends on.

## 0.72.0: Repair credit pays for transfers, not for finding them (development)

Built and run from a working tree; no commit carries this number. Its code is in git with 0.73.2 (`efa9c21`).

**Repair no longer waits for credit before looking.** Repair earns transfer
credit at `idle_bandwidth_fraction` of the measured link, and until now a
repair step could not start at all below one extent (4 MiB) of it. On node-f,
with its new 8T backend, that credit came to about 50 KB/s -- a tenth of a WAN
link measured at 450-560 KB/s -- so a step ran about every 80 s and probed 4
to 16 objects. Its push phase alone, one presence probe per object it held,
was about 14 hours before it pulled anything, and 2026-09-29 measured zero
bytes pulled. A step now runs whenever repair's weighted share allows. Presence
probes and index lookups are bounded by a fixed per-step operation budget (16);
each push or pull transfer needs credit that covers it, and a step stops at
the first one that does not and resumes there when the credit is due. A step
cut short by its probe budget is followed one maintenance interval later
rather than at the next credit or event.

Repair's transfer rate is unchanged: still `idle_bandwidth_fraction` of the
estimated link.

Diagnostics: `diagnostics.repair.pass_gates.credit` now counts steps that ran
and stopped at a transfer the credit did not yet cover; `ran` counts every
step. `share` and `quiescent` are as before.

## 0.71.0: Torrents can be added paused; a finished download shows its publication progress (development)

**A finished download says what it is waiting for.** A torrent that has
finished downloading is handed to the ingest only once all its verified
extents are published into the store, so the import adopts them and completes
in seconds. That publication can take minutes to tens of minutes (Avengers
Endgame on node-c, 2026-09-28: 378 of 624 extents behind at finish, 5.5 min),
and until now the job sat at `downloaded`, 100%, with nothing moving. Each
torrent job now carries `publication` -- extents and bytes published, and how
long ago the count last advanced -- and `waiting_reason:
"extent_publication"` while it waits.

**A torrent can be added paused.** `POST /api/v1/torrents/jobs` takes
`"paused": true`, which records the request with `desired: paused` in the
same metadata write as the add. Adding and then pausing was a race: a node's
scheduler could claim the waiting job and start it before the pause landed.
A node may still claim a job added paused, but it adopts it held, so it is
never checked or downloaded until it is resumed.

API additions (announce to Core and every client):
- `POST /api/v1/torrents/jobs` takes an optional `paused` (boolean; absent,
  null or false as before; any other type is `400 bad_request`). The job
  answers `desired: paused`, and resume works as for any paused job.
- Torrent jobs gain `publication` ({published_extents, extents,
  published_bytes, bytes, progress_age_ms} or null; a live field under
  `live_as_of_unix_ms`) and `waiting_reason` (`extent_publication` or null).

## 0.70.0: Transcode rate facts; node names (development)

**A node states how fast it has transcoded each kind of source.** Every
transcode generation that produced at least a minute of media records its
produced over producing media time, parked time excluded, keyed by the
source's class (video codec, bit depth and height class; or the audio codec
for an audio-only transcode). Each node publishes the median of its last 16
per class, with how many transcodes were running when they were taken, in
its Status `playback` block. Measured, never estimated; persisted across
restarts (`<state_path>/playback/transcode-rates.json`); a class never seen
is absent. No node test-decodes to fill one in. The case that forced it:
node-f decodes 4K HEVC 10-bit at ~0.33x real time, so a transcode of it cannot
be sustained there, and nothing told a client that before it chose the file.

**Node names.** An optional `node_name` in a node's configuration is shown
for that node on every node's Status as `nodes[].node_name`, beside `host`.

API additions (announce to Core and every client):
- Each node's `playback` block in `GET /api/v1/status` gains
  `transcode_rates: [{kind, codec, bit_depth, height_class, rate,
  observations, concurrent}]` (telemetry field 42), absent until the node has
  a finished transcode of at least a minute.
- Each `nodes[]` entry gains `node_name` (string, or `null` when the node has
  none; telemetry field 43).

## 0.69.0: Playback start reports progress (`start=async`) (development)

**A start reports its progress and fails only when progress stops.** Opt-in
per request: `?start=async` on a create or a `PATCH` answers `202` once the
request is admitted, and the node reports what the start has done -- its
stage, source bytes read, a transcode seek's pre-roll, media produced toward
the first fragment. The client decides how long to wait; the node fails the
start only when nothing has moved for `streaming.startup_no_progress_ms`. An
async `PATCH` keeps the playing generation serving until its replacement is
ready. Without the parameter nothing changes. Checked with Core and every
client before it was built (TODO/archive/2026-09-27-playback-start-progress-plan.md).

Measured on node-f (2026-09-28) with the start counters: a 4K HEVC 10-bit
transcode start took 8.6-11.9 s, decoding at ~0.33x real time, with output
advancing every second throughout.

New settings: `streaming.startup_no_progress_ms` (15000),
`streaming.start_wait_max_ms` (25000), `streaming.start_failed_retention_ms`
(60000).

API additions (announce to Core and every client):
- `POST /api/v1/playback/sessions?start=async`: `202`, `status:
  playback_starting`, the session with `stream.url: null`,
  `stream.close_url`, and `start` {stage, progress_seq, progress_age_ms,
  elapsed_ms, source_bytes_read, preroll_decoded_ms, preroll_total_ms,
  output_media_ms, first_fragment_ms, error}. Direct play answers `201` as
  before. `409 playback_starting` for a `PATCH` on a pending create.
- `PATCH /api/v1/playback/sessions/{id}?start=async`: `202`, the current
  session, and `pending.start`.
- `GET /api/v1/playback/sessions/{id}?after=&wait_ms=`: a long-poll on the
  pending start; `start` stays on a session once ready; a failed create is
  readable for `start_failed_retention_ms`.
- `DELETE /api/v1/playback/sessions/{id}/pending` abandons a pending update.
- `400 bad_start` for any `start` value other than `async`.
- Each node's `playback` block in `GET /api/v1/status` gains
  `startup_no_progress_ms`, `start_wait_max_ms`, `start_failed_retention_ms`
  (telemetry fields 39-41); `GET /api/v1/playback/status` carries the same.

## 0.68.0: Keyframe byte index for Direct Play (development)

**A Direct Play file's keyframe byte index.** A browser playing a file
directly reports what it has buffered by mapping bytes to time linearly,
which drifts on any file whose bitrate is uneven. The server now publishes,
per media id, the container's own index as (time, byte offset) pairs per
stream -- video keyframes, audio at most one a second -- sorted by offset,
with the file's size and duration as the end anchor. It is built once, after
the media's background profile or on the first request, stored as an
immutable DATA object referenced from the catalogue, and never built on the
playback path.

**The catalogue shard format is MCAT0022**: a media index section after the
profiles. MCAT0021 shards are still read.

API additions (announce to Core and every client):
- `GET /api/v1/catalogue/media/{id}/keyframes` answers `{status: ok,
  schema_version: 1, media_id, container, offsets: sample|cluster,
  size_bytes, duration_ms, streams: [{index, type, codec, entries:
  [[time_ms, byte_offset], ...]}]}`, `immutable`, `ETag` the media id; codes
  `400 bad_media_id`, `404 not_found`, `422 keyframes_not_supported`,
  `422 keyframes_failed`.

## 0.67.0: Per-account transcode bound; metadata editor API (development)

**One account can no longer take every transcode slot on a node.**
Transcode entitlements are per session, so an account could open sessions
until it held them all. `streaming.max_transcodes_per_account` (default 2,
`0` disables) bounds how many of one account's sessions on a node hold an
entitlement at once; reservations count, so simultaneous creates cannot race
past it.

**Search by kind and parent (proposal F, backlog item 9).** `kind` may repeat
and `parent` keeps one item's children, both before `limit`. The HTTP layer
now keeps every value of a repeated query parameter (`HttpRequest::query_all`).

**Item edits for the metadata editor (proposal G).** `PATCH
/api/v1/catalogue/items/{id}` changes only the fields present; `PUT` no longer
unbinds files or artwork a body leaves out; parents are validated
(`400 parent_not_found`, `400 bad_parent_kind`); a malformed body is
`400 bad_item` where it was `503 catalogue_unavailable`; a hand edit locks the
item against the scanner unless it says `"lock": false`.

**Manual entry joins existing parents (proposal D).** A hand-entered episode
or track can name its season, show, album or artist by id, so it lands in the
scanner's `tmdb:` or `musicbrainz:` hierarchy instead of a duplicate `manual:`
one. Items it writes carry the metadata lock unless `"lock": false`.

**Match to a provider reference (proposal C).** An unmatched file can be
matched to a TMDB movie or show, or a MusicBrainz release, by id: the server
fetches the record, builds the hierarchy, stages the default artwork and binds
the file as a scan match would. The metadata editor has its own provider
connections, outside the scan batch's request budget; both share MusicBrainz's
one-request-a-second pacing.

**Provider search (proposal A).** The metadata editor can search TMDB for
movies and shows and MusicBrainz for releases, and is told which results the
catalogue already holds.

**Artwork options and choice (proposal E).** The metadata editor can list a
provider's posters, backdrops, stills or covers for an item and choose one;
the server fetches it and makes it the item's artwork for that role. Provider
routes need the manager role even to read.

**Multi-file fixes.** A complete scan unbinds deleted files from manual items
(it already did from scanner items), looking for them across the whole
namespace so a manual binding outside the catalogue roots is kept. Files bound
to two playable items are listed. The media profile states the file's size.

**Direct play's Content-Type comes from the media info.** It was taken from
the file's extension alone; it is now the probed container's type, audio or
video by whether the source has a picture.

**A slow playback start says where its time went.** The media engine counts
what a starting pipeline has done -- source bytes read, a transcode seek's
pre-roll (decoded against total) and media past the origin at the muxer --
and the wait for the first fragment logs them: every second at DEBUG, and
once at INFO when the fragment arrives or the wait times out. Nothing new is
sent; this is the measurement step of the start-progress plan.

API additions (announce to Core and every client):
- Direct play `stream.mime_type` and the direct response's `Content-Type`
  follow the probed container and streams, not the file name.
- `GET /api/v1/manage/unmatched` gains `conflicts`: `[{media_id, item_ids}]`
  for a file bound to more than one movie, episode or track (a multi-episode
  file within one season is not one).
- `GET /api/v1/catalogue/media/{id}/profile` gains `size` (bytes, `null` when
  this node cannot find the file; that answer is served `no-cache`).
- `GET /api/v1/manage/providers/artwork?ref=&role=&season_number=&episode_number=`
  answers `{status: ok, options: [{option_id, role, width, height, language,
  preview_url}]}`.
- `POST /api/v1/manage/providers/artwork/choose` with `{item_id, role,
  option_id}` (optional `ref`, `season_number`, `episode_number`, `lock`)
  answers `{status: chosen, item}`; codes `bad_ref`, `bad_role`, `bad_number`,
  `no_provider_ref`, `option_not_found`, `provider_not_configured`,
  `provider_not_found`, `provider_unavailable`, `not_found`.
- Every method on `/api/v1/manage/providers` needs the manager role.
- `GET /api/v1/manage/providers/search?q=&kind=movie|show|album&year=&artist=&limit=`
  answers `{status: ok, results: [{ref, provider, kind, title, year, overview,
  artist (albums), catalogue_item_id (when held)}]}`; codes `bad_query`,
  `bad_kind`, `bad_year`, `bad_limit`, `provider_not_configured`,
  `provider_unavailable`.
- `POST /api/v1/manage/unmatched/{id}/match` accepts `{"ref": ...}`
  (`tmdb:movie:<id>`, `tmdb:tv:<id>` with `season_number` and
  `episode_number`, `musicbrainz:release:<mbid>` with `track_number`, optional
  `disc_number`) in place of `catalogue_item_id`; answers `200` with
  `status: matched`, `leaf_item_id`, `items`; codes `400 bad_ref`,
  `400 not_playable_ref`, `400 provider_not_configured`,
  `404 provider_not_found`, `503 provider_unavailable`.
- `POST /api/v1/manage/unmatched/{id}/manual` takes `season_id`, or
  `series_id` plus `season_number`, for an episode, and `album_id`, or
  `artist_id` plus `album`, for a track; codes `404 parent_not_found` (with
  `error.parent_id`) and `400 bad_parent_kind` (with `error.parent_id`,
  `error.expected_kind`, `error.parent_kind`); written items carry
  `external_ids.macha_metadata_locked = "1"` unless `"lock": false`.
- `GET /api/v1/catalogue/search` takes a repeatable `kind` and `parent`,
  filtered before `limit`; `400 bad_kind` for an unknown kind.
- `PATCH /api/v1/catalogue/items/{id}`; `PUT` keeps omitted `media_ids` and
  `artwork`; codes `bad_item`, `parent_not_found` (with `parent_id`),
  `bad_parent_kind` (with `kind`, `parent_kind`); edits set the metadata lock
  unless `"lock": false`.
- A create or `PATCH` over the bound is refused `429` with code
  `account_transcode_limit`, `error.transcodes`, `error.max_transcodes`,
  `scope: request`, `node_healthy: true`, `alternative_may_succeed: true`.
- The `account` block on create and on the listing gains `transcodes` and
  `max_transcodes`.
- Each node's `playback` budgets in `GET /api/v1/status` gain
  `max_transcodes_per_account` (telemetry field 38; older peers skip it).

## 0.66.0: Catalogue ignore terms; torrent jobs saved on change; shutdown order, simultaneous connects, ingest clear, empty objects (development)

**The cataloguer skips release samples.** `catalogue.scanner.ignore_terms`
(default `[sample]`) lists words that keep a file out of the catalogue: a file
is not catalogued when a word of its path below the scanner root -- a run of
letters and digits -- equals a term, ignoring case. `Sample/film.mkv` and
`film-sample.mkv` are skipped, `Samples of Joy.mkv` is not. An ingest hint for
such a file ends `no_match` with the new result code `ignored_term`.

**The HTTP reactor no longer reads a connection it has just closed.** After
`on_readable()` or `flush()` the loop asked whether the connection survived by
reading `connection.id` -- from the `Connection` those calls may just have
destroyed, on any client that disconnected mid-request. A heap-use-after-free,
found when an AddressSanitizer build of the node crashed within seconds of
serving clients; the existing HTTP tests catch it under ASan (six reports,
none now). The loop now asks by the id it took before the call.

**A sanitizer build of the node starts.** `MACHA_SANITIZE` builds replace
malloc, so glibc's arena bound has nothing to apply to; a node refused to
start with "cannot apply glibc allocator arena limit". The bound is now
reported unsupported there, as on a system without glibc.

**A peer connection's threads start once the connection is owned.** Each
connection started its reader and writer from its constructor, so an inbound
request arriving straight after the handshake could be dispatched before the
connection had an owner (`shared_from_this()` threw after the request was
counted, losing it and leaving the in-flight count high), and a writer
retiring early could reach `close()` while the thread handles were still being
assigned. Found by ThreadSanitizer (82 reports across the RPC and invariant
tests, none after). The threads now start from the owner once construction
has finished, and each waits until both handles are assigned.

**Torrent job state is written when it changes.** The torrent worker stamped
and saved every active job on every 500 ms tick: 40 rewrites of a 28.6 KB
`jobs.json` in 20 s on node-c with nothing downloading. A job's
`updated_unix_ms` now moves only when its persisted record changes, and the
file is written when a record changes; transfer counters alone are written at
most every 30 s.

**Restarting node-c failed 38 torrent extent publications.** `Service::stop`
withdrew DATA admission, stopped the local writer and cancelled outbound RPC
before it stopped the subsystem plugins, so for the seconds between, the
torrent subsystem went on publishing verified extents into a node that
refused every write ("object replication quorum unavailable", each logged
as failed and retried). Nothing was lost: an extent that is not journalled is
published again when the torrent resumes.

- Once startup has finished, a stopping node cancels filesystem I/O, then
  stops the torrent coordinator, the cluster job view and every plugin while
  it still admits DATA work and outbound RPC, and only then tears itself
  down. A stop during startup keeps the old order.
- The torrent backend hands its publish hook the backend's abort flag, which
  the store honours, so a write in flight when the torrent subsystem stops
  ends at once instead of holding the stop; such a write is not reported as
  a failure.

**A call made while two nodes connect to each other waits for the survivor.**
Two nodes that dial each other at once keep one session per lane: the lower
id keeps the one it dialled and retires the other. The higher id's call could
find its own dial already retired and the peer's session not yet registered,
and failed with "no canonical RPC route to peer". It now waits, up to the
connect timeout, for the peer's session.

**Clearing a cancelled ingest job no longer fails it.** `clear()` removed the
staging files of a job whose worker was still copying, so the worker's next
write failed and recorded the cancelled job as failed, and the clear returned
false. Files of an active job are now left to its worker, which removes them
as it lets go, and a failure met after the operator's cancel no longer
replaces it.

**Empty object files are pruned.** Every stored object carries a fixed header,
so a zero-byte object file is never an object; only a crash (rename durable,
data not) or external truncation leaves one. A read, a presence check that
stats, or the startup accounting scan that finds one now removes it and
reports the object absent, so repair fetches a good copy; before, a reopened
store reported it present by name and every read of it failed.

## 0.65.0: Unknown configuration keys are refused; playback headers moved into the body (development)

Three custom headers had crept into playback:

- `X-Macha-Idempotency: created|replayed` on a keyed session create is now
  the body field `idempotency` (`"created"` or `"replayed"`), present when the
  request carried an `idempotency_key`. **Clients reading the header must read
  the field.**
- `X-Macha-Playback-Trace` on a create, and `X-Macha-Playback-Trace` and
  `X-Macha-Playback-Stage` on a stage error, are gone. They repeated
  `trace_id` and `error.trace` / `error.stage`, which are unchanged.

**A node does not start on a configuration key it does not know.** Until now
an unrecognised key was ignored, so a misspelt one left its setting at the
default without a word. The loader now records every key it reads and refuses
the file if it contains any other, naming each one with its full path (for
example `storage.data.backends[0].reserve`). A `SIGHUP` reload of such a file
is refused the same way. **Check each node's `macha.yaml` before upgrading.**

Tests and documentation describe current behaviour only: tests that checked
removed code stayed removed are gone, and the documentation no longer
recounts superseded behaviour.

## 0.64.2: Import destinations ignore case (development)

**A lowercase release made a second folder for one film.** The 720p
Martian was imported into `/Movies/the lunarian (2015)/` beside `/Movies/The
Lunarian (2015)/`: the folder name comes from the release name, and the
existing-folder check matched case exactly. Names that differ only by case
are one name to anyone browsing, and to Windows, which Macha will run on.

- An import reuses a folder that already exists under another spelling, as
  spelt.
- A file whose name differs from one already there only by case is a
  collision and gets ` (2)`.
- The existing duplicate was merged by a rename (metadata only; the file kept
  its media id and catalogue binding) and the empty folder removed.

Case folding here is ASCII; the namespace-wide case policy the Windows port
needs is not yet designed.

## 0.64.1: Prompt replication sends only where there is room (development)

**node-c was pushing about 2 MB/s of refused writes into node-f.** Prompt
replication -- the loop that copies each new object to a second owner at
once, ahead of repair -- sent every new object to node-f, whose 10G backend had
81 bytes free, and requeued each refused 4 MB put every 30 s, indefinitely,
up to 4096 objects. Nothing counted it. The traffic filled node-f's site link:
round trips to it rose from about 60 ms to 235-440 ms, and every request that
touched node-f paid for it.

- An owner whose gossiped storage has less than an extent free is not a
  destination. With no owner that has room, the object is left to repair.
- A refused send is retried at most five times (30 s doubling to 4 min),
  then left to repair.
- `diagnostics.prompt_replication` (`GET /api/v1/status/diagnostics`):
  `queued`, `copies`, `failures`, `skipped_no_room`, `dropped`.

## 0.64.0: Torrents belong to the cluster (development)

**Cluster protocol 22: every node upgrades together.** The metadata snapshot
now carries torrent requests (SM15/SM16, DLT9), which a protocol-21 node
rejects.

**A torrent is added to the cluster, not to a node.** An add is recorded as a
request in metadata. Any node that runs the torrent subsystem may claim it:
the scheduler on each capable node claims waiting requests when it has a
slot and staging room, runs the download under the request's id, applies the
operator's intent to it, and writes its progress back (`awaiting_node`,
`downloading`, `importing`, `completed`, `failed`, `cancelled`). A claim holds
while its node is a member; a node absent for 10 minutes loses it and another
capable node starts the job again. A node that finds its claim taken over
deletes its copy. Concurrent writes merge by a fixed rule per field (cancel is
final, a later claim epoch wins, nothing moves backwards within an epoch),
never as operator conflicts. Jobs a node held before become requests it has
already claimed, on its first pass.

- `POST /api/v1/torrents/jobs` takes an optional pin (`node_id`, which must be
  torrent-capable) and `remove_after_ms`; answers `202` with `info_hash` and
  the whole `job` once the request is in metadata, so any node lists it at
  once. `torrent_already_added` is cluster-wide. A node without torrents takes
  adds. `503 metadata_unavailable` carries the new failure scope `cluster`.
- Jobs gain `phase`, `desired`, `desired_changed_unix_ms`, `desired_applied`,
  `desired_blocked_reason`, `pinned_node_id`, `live_as_of_unix_ms`,
  `remove_after_ms`, `remove_at_unix_ms`, `completed_unix_ms`; `node_id` is
  null while unclaimed; live figures are null when unknown.
- Actions record intent and answer `202` with the job; the owner applies them.
  With metadata unwritable, pause/resume/cancel on a claimed job still work:
  the owner applies them and publishes them later (new RPC `torrent_intent`).
- `PATCH /api/v1/torrents/jobs/{id}` changes `remove_after_ms`, or re-pins a
  job still awaiting a node.
- `GET /api/v1/torrents/nodes` lists the torrent-capable nodes for a
  selector: reachability, `accepting` and `not_accepting_reason`
  (`slots_full`, `staging_full`, `draining`, `unreachable`), slots and
  staging, plus `default_remove_after_ms`.
- **Removal after completion**, off unless set per job or with
  `torrent.remove_on_complete_after_ms` (0 to 24 h). `torrent.accept_new_jobs:
  false` drains a node.

**Job lists answer from memory.** Every node polls its peers' live torrent
state and ingest jobs in the background every 5 s; no list or lookup waits on
another node (on 2026-09-27 a list waited 0.1-5 s on node-f's congested link).
Every torrent route works on every node, including ones without the plugin.
The ingest list gains `sources`, so a node whose jobs are stale or missing is
visible.

Found watching the day's imports, fixed:

- **A clear no longer deletes the payload in the request.** It is moved into
  staging's `.trash` and deleted in the background (it counts against the
  staging limit until then). A clear that deleted a 75 GB payload in the
  request took 34 s on a busy disk; the client gave up.
- **A catalogue hint newer than its batch's snapshot is deferred, not
  failed.** Outpost S02E13 was adopted a second after its batch read the
  namespace, judged `path_missing` (terminal), and never catalogued. New hint
  code `path_not_yet_visible`.
- **Clearing a job keeps its failed catalogue hints**, the record that a file
  was never catalogued.

## 0.63.0: A faulted thread runs again or says why not; one job per torrent (development)

**The torrent worker died on node-c on 2026-09-26 and nothing noticed.** A
torrent had been added twice. libtorrent keys a torrent by its info hash and
answered the second add with the first one's handle, so two jobs owned one
torrent. Cancelling one removed the torrent (deleting the other's payload);
the other job's handle then named nothing, and the worker's next held-pieces
pass threw `invalid torrent handle used`. `run_supervised` logged it and let
the thread end. For a day every job read what it last read -- two finished
downloads were never handed to the ingest, and a torrent added afterwards
downloaded 30 GB that Macha never tracked -- while `subsystems` said the
torrent plugin was `running`.

- **Every thread says what a fault means for it.** `run_supervised` is
  replaced by three entry points, chosen at each of the 42 thread sites:
  `run_supervised_loop` (a service loop; run again after a backoff of 1 s
  doubling to 60 s), `run_supervised_once` (a connection, a transcode, a
  start-up phase, a scan; ends, its owner decides), and
  `run_supervised_escalating` (a plugin subsystem's thread; the supervisor
  rebuilds the subsystem). Every fault is logged at ERROR and counted in a
  new `threads` block in `GET /api/v1/status`.
- **The torrent worker escalates** through the plugin's fault sink, which it
  never had: a fault it cannot pin on one job rebuilds the subsystem from
  `jobs.json`, visible in `subsystems` as `restarting` with `last_fault`.
- **One job's fault is that job's.** A libtorrent or bookkeeping exception
  while sampling, reporting pieces, saving resume data or handling an alert
  for one job fails that job (`torrent_fault`) and removes its download; the
  worker carries on with the rest.
- **One job per torrent.** A second add of a torrent a job on that node
  already holds (any state, until cleared) is refused: `409
  torrent_already_added`, naming the holder in `id` and `node_id`.
  libtorrent's `duplicate_is_error` is set as a backstop. Two jobs recorded
  for one torrent before this restore as one: the older keeps it, the newer
  is `failed` with `duplicate_torrent`.
- **A torrent leaves the session one way.** Cancel, clear, the hand-off to
  ingest and add-rollback all go through one removal that also drops the
  handle; `clear` used to leave a failed job's torrent in the session. The
  handle table is read and changed only under the manager's lock: the worker
  walked it unlocked while API threads changed it.
- `cancel` is logged (`torrent cancelled id=... payload_deleted=...`).

API changes: new `409 torrent_already_added` on `POST /api/v1/torrents/jobs`;
new job `error_code`s `duplicate_torrent` and `torrent_fault`; new `threads`
array in `GET /api/v1/status`.

## 0.62.3: Why repair did not run is visible (development)

After 0.62.2 node-c's repair examined nothing at all, while the maintenance
thread spent each pass in metadata convergence with node-f (about 19 s a run
during an import, rescheduled every time). Which condition then kept the data
repair step from running could not be seen. `diagnostics.repair` adds
`pass_gates` -- per pass, whether the step `ran` or was turned away by the
weighted `share`, a `quiescent` wait, or `credit` -- and `last_credit_bytes`.

Test-only: the cluster torrent-visibility case now waits for node 2's torrent
subsystem before acting through it; it answered 503 "torrent subsystem is not
available on this node" when it was still starting. 60/60 on node-f after.

## 0.62.2: A released torrent is not held by its own resume data; repair progress is visible (development)

**Smallbridge stayed held after 0.62.1.** Resume data restores the flags it was
saved with, so a torrent saved while held came back paused and not
auto-managed whatever its job said. Restore now sets both from the job:
held only if the job is `paused`.

**Repair's progress is visible.** `diagnostics.repair` adds `push_examined`,
`pull_examined`, `bytes_transferred`, `passes_completed` and
`push_phase_complete`, cumulative since start. Until now whether repair was
moving at all could be told only from a trace-level log line.

Correction to 0.62.1's notes: the probes and puts node-f kept receiving were
mostly an import's own writes (every new extent goes to both owners), not
repair; 0.62.1's skip covers repair only.

## 0.62.1: Repair skips a peer with no room; a staging-blocked torrent is not held at start (development)

**Repair spent its whole budget on a full peer.** With repair's local check
cheap in 0.62.0, the push pass reached node-f: a 10G store with 81 bytes free,
still an owner of every extent at replicas 2 on two nodes. Every live object
cost node-c a WAN probe and a refused 4 MB put (node-f received 12 of each a
minute, its store unchanged), and the pull never reached an extent node-c
lacked. A peer whose advertised free space cannot take an extent is no longer
probed or sent one; the copy stays under-replicated.

**Smallbridge stayed blocked after 0.61.0.** 0.61.0 added `blocked` jobs held at
start. A held magnet never fetches its metadata, so its size stayed 0 and the
staging check that releases it never ran. Only operator-paused jobs are held at
start now; a `staging_full` job is added normally and held again by the staging
check once its size is known, as before 0.61.0.

Nothing on the wire changes.

## 0.62.0: Repair reaches what is missing; a failed torrent follows its resumed ingest (development)

**Repair read every extent it already had.** To decide "this node holds it",
both repair passes read, decrypted and hashed the whole extent under a DATA
lease. On node-c one pass was a full read of its 1.5 TB store, and at a busy
node's share (0.59.0) it checked about one extent every thirty seconds: years
to reach the extents it lacked, which is why it never reported the data lost
with node-e. Presence is now an index lookup. A corrupt local copy is found by
scrub and by reads, which verify every object they consume, and removed there;
repair then restores it.

**A failed torrent job stayed failed after its ingest was resumed.** Only the
torrent's own `retry` brought it back; resuming the ingest through its own
route (Ostia, node-c, 2026-09-25) ran the import while the torrent job stayed
`failed`, and its staging reservation was never released, which kept
Smallbridge `blocked` with `staging_full`. A failed job whose linked ingest is
running again now mirrors it, and releases staging when it completes. The
ingest tells the torrent manager when it resumes a job, so an idle manager
wakes for it.

Nothing on the wire changes; a torrent job may now leave `failed` without a
torrent action.

## 0.61.0: Torrents no longer re-check everything on restart, and paused means paused (development)

**After a restart, torrents sat in `verifying` with no progress and no ETA.**
node-c, 2026-09-25: the disk backend was re-hashing a paused torrent's staged
payload at the disk's full 90 MB/s, and every other torrent was queued behind
it for what would have been about an hour.

- **Resume data is kept.** Nothing was saved, so each restart re-added every
  torrent from its magnet and re-hashed every staged byte. Each job's resume
  data is now written when a check or download finishes, on pause, every
  five minutes and at shutdown, to `state/torrent/resume/<job>.resume`, and a
  restart adds from it: the pieces it names are trusted while their files are
  intact. Data for another torrent, or a damaged file, is refused and the
  torrent is checked in full as before. The first start of 0.61.0 has no
  resume data yet and still checks.
- **Paused means paused.** Every pause (operator, `staging_full`, restore at
  start, and the wait for publication after a download) was a plain pause of
  an auto-managed torrent, and libtorrent's queue manager restarts those:
  measured on node-f, a torrent paused straight after being added was running,
  fully checked and seeding three seconds later. A held torrent is now taken
  out of the queue as well as paused, and paused and blocked jobs are added
  held at start.
- **`verify_queued`**, a new torrent job state: waiting for another torrent's
  check (libtorrent checks one at a time). `verifying` is now only the check
  in progress, with `eta_seconds` estimated from the check's own rate.

## 0.60.0: Close a session from a page that is going away; leaving transcode frees the slot (development)

**A page reload left its session, and the node's transcode slot, held.**
A browser unloading a page does not complete a preflighted request, and a
cross-origin `DELETE` carrying a bearer is always preflighted, so the close
the web client sent on page exit never arrived (node-f, 2026-09-25 11:31Z: the
next transcode was refused 429 until the idle rule).

- **`POST /api/v1/playback/sessions/{id}/stream/{token}/close`**, new. The same
  teardown as `DELETE`, authorised by the session's signed stream URL (the
  prefix of `stream.url`) with no `Authorization` header and no body: a CORS
  simple request, for `sendBeacon` or a keepalive `fetch` on page exit. `204`
  when closed or already gone, `404 not_found` for a live session with the
  wrong token, `405` for anything but `POST`.

**A session switched out of transcode kept the slot.** The entitlement was
released only on `DELETE`, expiry or `transcode_entitlement_idle_ms` without
stream activity, so a viewer who changed to direct play held the node's only
transcode slot while watching and refused everyone else (node-f, 2026-09-25
08:57Z).

- A `PATCH` that leaves transcode now releases the entitlement: video when the
  new plan no longer transcodes video, audio likewise. A sibling session on the
  same logical viewer keeps it, as with the idle release. Switching back
  reacquires it and may be refused `resource_limit`, as any `PATCH` may.

## 0.59.0: Replica repair is paced, never stopped (development)

**Repair stopped whenever the node was busy, and node-c was always busy.**
From 0.53.0, any loader byte in the 2 s quiet window counted as busy, and a
busy node gave repair nothing: its byte budget was `busy_bandwidth_fraction`
(0.0, the default and the cluster's setting), and its slice ended, cancelling
anything in flight, on any viewer, mount or loader activity. With torrents
and ingest running on node-c almost all the time, it was still roughly 0.9 TB
short of a copy of node-e's data when node-e left on 2026-09-24. That data went
with node-e: files dated 2026-08-31 and earlier now fail `extent unavailable`
on both nodes.

- **Weighted, like viewer and loader.** While a viewer, the mount or the
  loader is busy, repair runs in bounded turns with a proportional cooldown,
  `repair_weight` time for every `foreground_weight` of theirs:
  `maintenance.foreground_weight: 95` and `maintenance.repair_weight: 5` by
  default, 1..10000 each, zero refused at startup. Idle, it runs within
  `idle_bandwidth_fraction` as before.
- **Its budget no longer drops to zero.** Repair earns credit at
  `idle_bandwidth_fraction` at all times, and the weights decide its share of
  the time. `busy_bandwidth_fraction` now governs rebalance and scrub only.
- **A turn ends between operations.** An extent probe, push or pull already
  in flight completes and is kept. A pull in flight when the node became busy
  was abandoned, or its bytes discarded after they had arrived.
- Maintenance wakes when repair's next turn is due instead of waiting for an
  unrelated event.

Nothing changes on the wire.

## 0.58.3: Two files of one ingest job never share a destination (development)

**Ostia's ingest failed `destination_conflict` on every retry.** The planner
checked only the filesystem for a collision, so two source files of one job
could be planned onto the same path: Ostia's two seasons each had an
`Extras/Menu Art.mkv`, both planned `/Movies/Menu Art/Menu Art.mkv`, and the
second failed once the first was in (node-c, 2026-09-25, job `b0f01a83`).

- Destinations already given to earlier files of the job now count as taken,
  for media and sidecars.
- A job planned before this is resolved on resume: unfinished files sharing a
  destination get the next free suffix and a fresh partial, logged once each
  as `ingest destination shared within job`.

Nothing changes on the wire.

## 0.58.2: Torrent jobs carry their info_hash; search results backed by a .torrent can be started (development)

- **`info_hash` is set.** It was declared, serialised and persisted, and never
  assigned, so every torrent job reported `null`. It is now taken from
  libtorrent's status when a torrent is added, and jobs saved without one,
  finished ones included, are backfilled from their magnet at start. Lowercase
  hex: the v1 SHA-1 when the torrent has one, otherwise the v2 SHA-256.
- **A search result backed by a `.torrent` URL can be started.** Resolving an
  `acquisition_ref` can yield a trusted provider's `.torrent` URL, but every
  placement went through the magnet-only path, so such a result always failed
  with `409 placement_failed` / `add_failed`. A resolved search result now
  goes to the path that fetches it, locally or on the node it is placed on
  (an older peer ignores the flag and behaves as before). A magnet sent by a
  client is still never fetched.

**The daytime crashes of 2026-09-24 were 0.58.1's bug.** A core from a SEGV
on node-c at 2026-09-25 03:49:56Z, on 0.58.0 and 16 s after a finished
torrent was removed, has the same stack as the two shutdown aborts:
`publisher()` -> `file_storage::file_path` on a freed torrent. 0.58.1, which
removes that read, has been live on both nodes since 07:26Z.

## 0.58.1: A torrent's publisher no longer reads a torrent that has gone (development)

**node-c aborted on every service stop and crashed repeatedly on
2026-09-24.** Two core dumps, captured once core files were enabled, show the
same stack: the torrent disk backend's publisher thread calling
`file_storage::file_path` on a torrent already freed, a garbage string
length, an allocation throwing, and nothing on that thread to catch it.

libtorrent hands a disk backend its file list by reference together with the
torrent as an owner, and its own backend keeps that owner. Macha's kept only
the reference, so a publication still queued when the torrent went -- freed
at session shutdown, or removed after a finished download -- read freed
memory.

- The storage holds the torrent owner, as libtorrent's backend does.
- Extents are read back through the path planned when the torrent was added,
  never through libtorrent's file list.
- Publications queued for a removed torrent are dropped, not retried for
  ever.
- An exception in a publication is logged and retried; it can no longer end
  the process.

Tested by removing a torrent with a publication in flight and two queued: the
file list stays alive until the in-flight one finishes, the queued ones are
dropped, and it is then released. The test fails against 0.58.0. Two of the
day's five crashes followed a finished torrent's removal within two seconds;
whether the other three were this too, the next core will say.

## 0.58.0: The server plays what it is told and chooses nothing (development)

Operator, 2026-09-24: **"The server supplies facts, operations, then does what
it's told."** Playback is by `media_id`: a catalogue item is a title, its
`media_ids` are its files, and choosing the file, the mode, the streams and
the container is the client's decision, made from
`GET /api/v1/playback/media?item_id=`.

**Breaking API change, hence a minor version.** A request that 0.57.0 accepted
is refused here: clients cannot ask for a title, only for a file. It was
first built and deployed as "0.57.1" on 2026-09-24 and renumbered before it
was tagged. **Every client must check what it sends and parses.**

- **`POST /api/v1/playback/sessions` requires `media_id` and refuses
  `item_id`**: `400 media_id_required`, `400 item_id_not_accepted`. `PATCH`
  refuses `item_id` too and switches file only by `media_id`. Until now an
  `item_id` alone made the server rank the item's files (direct over remux
  over transcode, then list order) and play the winner. A file no title
  references stays playable by its `media_id`.
- **An open choice is refused, not filled.** One candidate is a fact and is
  used. Several with no instruction, or an instruction matching none or
  several, is `400` with `status` and `error.code` `choice_required` or
  `choice_not_available`, `error.choice` (`video_stream`, `audio_stream`,
  `subtitle_stream`, `container`) and `error.choices` (the candidates).
  - `preferences.container` is **required for `remux` and `transcode`**; there
    was a silent `fmp4` default.
  - An `audio_language` or `subtitle_language` the media lacks is refused;
    it used to fall back to the default track without saying so. A language
    two streams share must be narrowed to an index.
  - New `preferences.video_stream`; the first video stream was always used.
  - `direct` refuses nothing unnamed: the file is served untouched and the
    player picks its tracks, so `output` then names no selected stream.
- **Session `options.media_ids` and `options.can_switch_media` are gone**, and
  so is `item_id` on the session. A title's files come from the facts route.
- **Facts: copy support is per stream.** `operations.copy_into_fmp4` and
  `copy_into_mpegts` (which described the first video and audio stream only)
  are replaced by `copy_into: {fmp4, mpegts}` on every video and audio stream.
  Each file now gets the whole probe allowance instead of sharing one
  deadline across a title.

**A namespace node below the metadata write floor is `MetadataNotReady`.**
On 2026-09-24 node-c failed an ingest with "namespace node could not reach
the metadata durability floor" while its only peer restarted. It was a bare
`runtime_error`, so 0.57.0's block-and-retry did not apply; it now does.

## 0.57.1: the server plays what it is told and chooses nothing (renumbered) (development)

- Same release as 0.58.0: playback sessions require `media_id` and refuse `item_id`, and an open stream or container choice is refused with its candidates.
- Built and deployed to the test cluster as 0.57.1, then renumbered 0.58.0 before any tag because it breaks clients. See 0.58.0.

## 0.57.0: A torrent is imported once it is published, and a metadata outage no longer kills an ingest (development)

Finishes stage 2 of `TODO/archive/2026-09-23-torrent-disk-backend-plan.md`, and
ships the three fixes that plan promised with stage 1.

**A downloaded torrent is handed to the ingest only once every extent is
published.** On 2026-09-24 Pretty Stranger finished downloading with
publication still 30-odd extents behind; the ingest was submitted at once,
found an incomplete extent journal, and copied the whole film without saying
why. The torrent manager now keeps a finished torrent paused in `downloaded`
until the disk backend reports all its extents published, then submits the
ingest, which adopts them. If publication makes no progress for 10 minutes the
manager gives up waiting, logs a `WARN`, and imports anyway; what is missing
is copied.

- Logged: `torrent downloaded; import waits for extent publication ...`, then
  `torrent extents published; importing ...` (or the stall `WARN`).
- The ingest now says why it copies a file whose torrent has a journal:
  `ingest copying path=...: no published extents journalled` or `...: extent
  journal incomplete bytes=N of M`.

**An ingest that meets unwritable metadata blocks and retries instead of
failing.** `MetadataNotReady` (no metadata quorum, a DATA or CONTROL retention
floor not met) is a cluster condition that usually passes in minutes; on
2026-09-23 it killed seven ingests. The job now goes to `blocked` with
`error_code` `metadata_unavailable` and is retried every `blocked_retry`, and
it completes when metadata is writable again (tested with a peer stopped and
restarted). One `WARN ingest blocked ...` when it blocks; retries log at
`DEBUG`. An adoption that fails this way still falls back to copying,
because a missing object and an unreachable peer look the same from here.

**`ensure_control_local` no longer waits for DATA credit.** It took a 4 MiB
speculative DATA credit to check a local control object of a few KB, so under
DATA pressure the wait was abandoned and the commit that needed the object
failed with `CONTROL retention floor unavailable`. The control store is not
on the DATA device, and no other control-store access takes that credit.
When no peer can supply a missing control object it now logs `WARN control
object unavailable id=... peers_asked=N last_failure=...` instead of
returning false silently.

**DATA device pressure onset and release are logged**, once per transition:
`DATA device pressure onset slowdown_percent=...` and `DATA device pressure
released ...`.

**API: clients must check.** No field or code is new, but two states now
last longer or appear where they did not:
- A torrent job stays `downloaded` for as long as its publication takes
  (seconds to minutes) instead of passing straight to `importing`.
- An ingest job, and the torrent job linked to it, can be `blocked` with
  `error_code` `metadata_unavailable` and recover by itself, where before it
  became `failed`.

## 0.56.0: Every response has a status code; codes are primary (development)

Operator rule, 2026-09-24: **every response carries a snake_case status code,
success included. Normal flow has the code and no message. Errors and warnings
have the code plus an English message; the code is what clients act on, the
message is for people and is never the only signal.** Clients are responsible
for sorting and presentation; the server sends data and codes.

**API changes. Every client must check what it parses.**

1. **`status` on every JSON object response.** Stamped once, centrally, on the
   HTTP worker before compression: `"status":"ok"` on a success that does not
   state its own; a handler's own `status` is kept (e.g. catalogue media-info
   `"pending"`); every `http_error` response has `"status"` equal to its
   `error.code` (e.g. `"not_found"`); any other error body gets `"error"`.
   Streams, 204/304 and non-JSON bodies are unchanged. The key is added at
   the start of the object; no existing key moves.
2. **Error envelope unchanged**, plus the top-level `status`: `error.code`,
   `error.message`, optional `error.reason` and the failure axes. There is
   no `error.detail`.
3. **`placement_failed` (409) now carries `error.reason`**: `node_not_member`,
   `node_refused`, `node_unreachable`, `node_did_not_start`, `missing_uri`,
   `add_failed`, or the peer's own code.
4. **Ingest jobs: `error_code` beside `error`** (null when none). Blocked:
   `source_unavailable`, `source_not_regular`, `source_scan_interrupted`,
   `source_changed_during_scan`, `source_disappeared`, `source_changed`,
   `source_unreadable`, `source_seek_failed`, `source_short_read`. Failed:
   `source_is_symlink`, `no_supported_media`, `destination_parent_not_directory`,
   `partial_not_file`, `destination_conflict`, `namespace_short_write`,
   `size_mismatch`, `metadata_unavailable`, `filesystem_error`,
   `import_failed` (also given to jobs recorded before this release).
5. **Torrent jobs: `error_code` beside `error`**: `restore_failed`,
   `ingest_missing`, `ingest_cancelled`, `torrent_error` (libtorrent's),
   `staging_full` (blocked), `ingest_submit_failed`, `torrent_failed` (jobs
   recorded before this release); a job that failed because its ingest did
   carries **the ingest's own code** (e.g. `no_supported_media`), else
   `ingest_failed`. While importing, a torrent mirrors its ingest's code
   and message.
6. **Catalogue hints: `result` is now a code, not a sentence**: `matched`
   (was empty), `outside_catalogue_roots`, `not_media_file`,
   `no_media_candidate`, `no_provider_match` (the "after N candidates"
   suffix is gone; `candidate_cursor` still says how far it got),
   `already_stored`, `profile_prepared`, `media_not_live`,
   `manual_existing_item`, `manual_metadata`. **`error_code` beside
   `error`**: `path_missing`, `content_not_committed`,
   `provider_budget_exhausted`, `provider_unavailable`, `provider_error`,
   `catalogue_conflict`, `catalogue_unavailable`, `catalogue_error`,
   `artwork_durability_unavailable`, `no_immutable_identity`,
   `yielded_to_playback`, `media_information_error`.
7. **Status diagnostics: `error_code` beside `error`**: `upnp`
   (`igd_not_connected`, `port_mapped_elsewhere`,
   `mapping_verification_failed`, `add_mapping_failed`, `discovery_failed`,
   `support_not_built`); `external_ip` (`lookup_failed`); `startup`
   (`recovery_failed`); node reachability items (`rpc_failed`);
   `/api/v1/catalogue/status` (`converging`, `unavailable`). `check` already
   had its code in `self_probe`.

A cluster-wide torrent add between peers now carries `error_code` too, so a
refusal on the far node reaches the client as the same code.

## 0.55.1: Extent publication does not depend on piece alerts (development)

**On its first real torrent, stage 2 stopped publishing at 162 of 436 extents
and never resumed** (Trackwatching, node-c, 2026-09-24). The download
finished; a stack trace showed the publisher idle on an empty queue: the
remaining extents were never queued, because the verifications of their
pieces never reached the disk backend. The ingest fell back to copying, as
designed, so the film imported correctly -- the old way.

Verification rode on one `piece_finished_alert` per piece, and libtorrent's
alert queue is bounded and drops on overflow. Whether it dropped here cannot
be proven after the fact: `alerts_dropped_alert` went to the alert bridge at
`DEBUG` and the nodes run `torrent.log_level: INFO`.

The torrent's own have-bitfield is now the record and alerts are a hint:
every held piece is reported to the backend when a torrent is checked, when it
finishes (`torrent_finished_alert`), and every 10 s while the manager runs.
A lost alert delays an extent by at most that interval. Reporting a piece
again publishes nothing twice (tested).

`alerts_dropped_alert` is now a `WARN`, so the next occurrence says so, and
the backend logs `torrent extents all published save_path=... extents=N` when
a torrent's last extent is published.

## 0.55.0: A torrent's extents are published as they verify (development)

Stage 2 of `TODO/archive/2026-09-23-torrent-disk-backend-plan.md`. **The torrent's
disk backend now publishes each file-relative extent of the payload to the
store the moment every piece covering it has verified**, and records it in an
extent journal (`.macha-extents`) in the job's staging directory. When the
download finishes, **the ingest commits each file by naming those extents
instead of copying the file a second time**: one metadata commit per file,
no checkpoints, no copy pass.

- Extents are the node's `extent_size` (4 MiB), file-relative, so they are
  exactly the objects a copy would have produced, and deduplicate the same
  way. An extent may span several pieces, or parts of two.
- Publication is loader-class, durable (`put`, not deferred), and runs on its
  own thread, off the I/O strand, so a slow put never holds up the torrent's
  disk writes. A failed put is retried after 30 s.
- Verification comes from libtorrent's `piece_finished_alert`; after a resume
  or a recheck, which report no per-piece alerts, every piece the torrent
  already has is reported from `torrent_checked_alert`. Extents the journal
  already records are not published again.
- **The journal is a claim, not proof.** The commit's DATA retention barrier
  refuses a manifest naming objects the cluster does not hold; the ingest
  then logs `could not adopt published extents ...; copying instead` and
  copies. Tested both ways.
- Torrents now download **sequentially**, so extents complete in order and are
  read back for publication while still in page cache.
- Deleting a torrent's files deletes its journal.

The payload file is still the assembly area for its extents; the one function
that reads an extent back (`read_extent`) is where a staging format of
macha's own would replace it.

Watch for: `ingest adopted published extents` against `could not adopt ...
copying instead`. If publication falls behind a fast download, files still
incomplete when it finishes are copied as before.

## 0.54.1: Artwork is downloaded once, not once a day (development)

**Every artwork URL changed at UTC midnight, and every browser downloaded every
poster again the next day.** The signed artwork URL's expiry is rounded to a
bucket of `catalogue.api.artwork_capability_ttl_ms`, which is what keeps it
byte-identical and therefore cacheable, and the response's `max-age` equals
that TTL. At the 24-hour default both rolled over daily. The default is now
**30 days**. No node set the key, so every node takes the new default.

**Artwork responses now carry an `ETag`**, the artwork's id (it is a content
hash), and a request whose `If-None-Match` matches is answered `304` with no
body **before the artwork is read at all**. So a browser revalidating a poster
it holds never pays a cold read for bytes it already has. Before this,
artwork had no validator, so an expired cache entry was a full re-download.

**`Timing-Allow-Origin: *`** on artwork, so a cross-origin client can measure
how long a poster took instead of reading zeros.

Reported by the web client session (2026-09-24): a first read of a 77 KB
poster from node-c took 1.1 s at about 1 Mbit/s, and posters seemed to go
slow at random -- each one expiring on its own 24-hour clock. This release
removes the daily expiry and the re-downloads. **It does not change how long
a cold read takes.** That read waits behind loader I/O on a busy DATA disk
(the loader-I/O item in `TODO/ACTIVE.md`), which is still open.

## 0.54.0: The torrent's disk I/O is macha's disk I/O (development)

**libtorrent now does its file I/O through a disk backend of macha's own, and
every read, write and hash it performs is admitted by the DATA arbiter at
loader class and timed into the disk service monitor.** Until now libtorrent
used its default backend: ten threads of plain file I/O that neither admission
nor the monitor ever saw. On 2026-09-23 that pool wrote 65 MB/s of torrent
payload onto node-e's DATA spindle (91% busy, ~190 ms per write). The monitor
measured macha's own extent writes taking 30-100x their expected time,
declared the device pressured, and the arbiter throttled publication to one
slot -- which node-c and node-e then each held across a put to the other.
Seven ingests died with `CONTROL retention floor unavailable before metadata
publication`. The diagnosis is in
`TODO/archive/2026-09-23-torrent-writes-starve-publication-incident.md`.

The backend (`src/torrent_disk_io.cpp`) implements libtorrent's
`disk_interface` on the public API only, for 2.0 (the nodes) and 2.1:

- **Admitted as a loader.** An acquisition is durable work someone asked for,
  so it yields to a slow device only when a viewer would otherwise wait
  (law 3), like the ingest that follows it.
- **Measured on the right device.** The torrent's I/O is fed to the DATA
  device's monitor only when staging shares that device, which it does on
  every node today. The monitor's verdict now describes the load that is
  actually on the disk.
- **Backpressure, not a clamp.** When admission holds writes back, the
  queued-write limit (`max_queued_disk_bytes`) tells libtorrent to stop
  reading from peers until the disk drains: the network rate follows what the
  disk admits.
- **Bounded.** `torrent.disk_threads` (default 2) workers, and at most 64 open
  descriptors per torrent, where a discography is thousands of files.
- **Ordered.** One torrent's jobs run strictly in the order libtorrent issued
  them, because libtorrent may ask for a piece's hash before the writes of its
  blocks have completed.

Payload is still written in the torrent's own file layout under the save path,
so the ingest that runs after a download is unchanged. Assembling extents in
staging and publishing each one as it is verified is the next stage of
`TODO/archive/2026-09-23-torrent-disk-backend-plan.md`.

**Removed: `torrent.pressure_download_rate`**, the rate clamp that flipped on
and off with a two-second viewer window. node-e logged 287 clamps and 287
restores in one hour on 2026-09-23, and the torrent wrote 65 MB/s throughout.
A node that still sets the key is unaffected; the parser ignores it.

**Added: `torrent.disk_threads`** (default 2, at least 1).

Tests: a new `macha-tests-torrent` binary drives the backend through
`disk_interface` as a session does, including a loopback swarm that
downloads a hybrid v1/v2 multi-file torrent three times over and checks the
payload is byte-identical, every admission was loader class, every credit
came back, and delete left no payload and no open descriptor. 200/200 on
node-e. It links libtorrent, which `macha_core` and `macha-tests` never do.

## 0.53.2: The torrent alert stream has its own log level (development)

**`torrent.log_level`.** With the process at `DEBUG`, libtorrent's DHT and
tracker alerts were 99,088 of the 99,187 lines in node-c's journal -- 99.9% --
and had evicted every line of the previous night's diagnostic record within
nine hours. The alert bridge now has its own threshold, independent of
`log_level` in the same way `ffmpeg_log_level` is: `INFO` (the default) keeps
the explicit listen, DHT-bootstrap, port-mapping and warning lines and drops
the per-alert chatter; `DEBUG` bridges every alert the session subscribes to;
`ALL` additionally subscribes libtorrent's internal tracker, peer, session,
torrent and DHT log categories. Like the ffmpeg bridge it emits past the
process filter, so a node at `INFO` can still turn it on. Applies live on
reconfigure.

## 0.53.1: A commit publishes what changed, not what exists (development)

**Every metadata commit re-uploaded its entire control graph to every peer, on
every commit, whether or not the peer already held it.** `retain_control`
collected the commit's referenced control objects and `put_graph_on` sent all
of them, with no presence check anywhere on the path. That was tolerable while
a graph was 65 catalogue shards. Once the namespace became tree-backed a commit
referenced its whole spine, and the cost stopped scaling with what changed and
started scaling with how large the library had grown.

Measured on node-c on 2026-09-22: **three minutes of importing produced 25
commits, pushed 5,469 control objects to peers, and grew the control store by
zero objects.** Over two hours it pushed 8,924 against a store holding 4,162.
All of it was already on both ends.

It is the same defect 0.51.0 fixed on the replication path - "a node already
present is not re-replicated" - which was never applied here.

A commit now asks each peer which of the referenced objects it is missing and
sends only those, over a new CONTROL-plane `have_control_objects` message.
`have_objects` could not answer this: it reads `local_store()`, so it can say
nothing about control objects. The new handler reads `control_store()` and
takes no DATA admission at all, because law 1 does not let a control index
lookup wait on the DATA arbiter. A peer too old to know the message answers
with an error and is sent the whole graph, exactly as before.

The bytes are also read lazily now. The old form materialised every referenced
object out of the control store up front, so a commit decrypted its whole spine
to discover the peer wanted none of it.

**The symptom this was found through:** `ingest failed: CONTROL retention floor
unavailable before metadata publication`, on node-c and then node-e, killing
ingest jobs outright. 840 concurrent puts overran the connection's outbound
queue, every candidate peer was skipped, and the node ended with `retained=1`
against `required=2`. The publication is now bounded to a quarter of the
smaller of the connection's two budgets as well, so a large graph cannot
exhaust a resource it shares with heartbeats, metadata commits and status
traffic.

**And three `catch` blocks on the RPC path were discarding the reason a call
failed**, so a self-inflicted concurrency limit reported itself as
`no canonical RPC route to peer` - a dead network link. `peer outbound queue
full` had never once been logged on any node in the cluster. The reason now
travels with the error.

## 0.53.0: The disk resource manager, audited (development)

The operator called a gate on this mechanism after it had been wrong twice in
one afternoon, and the audit found it wrong in five more places. Everything
here comes out of that audit, worst first. Nothing in it is verified on the
cluster yet.

**Every DATA read was measured with a size of zero, so the flat threshold this
model exists to replace was still live on the read path.**
`StoragePool::get()` starts its timer before the read, because a read's size
is only known once it has succeeded, and the `DiskServiceTimer::note_bytes()`
call that exists for exactly that purpose was never written - anywhere in the
tree. Every read was therefore judged against the fixed 25 ms per-operation
overhead alone, with no per-MiB allowance at all: precisely the 0.51.0 bug
that 0.52.0 was supposed to have removed, surviving inside the fix for it.

Measured on node-e while auditing: `sdb` serving 53.7 reads/s at 240 KB average
and 30.9 ms average service - a healthy spinner - and the node had entered and
left pressure **twelve times in the thirty-four minutes** since it started
0.52.0, clamping an operator's torrent download each time, with nothing being
watched anywhere on the cluster. `test_a_read_is_measured_with_the_bytes_it_returned`
drives real objects through a real pool and fails without the call.

**The torrent rate clamp never had law 3's second clause.**
`TorrentManager::follow_device_pressure()` clamped the download rate whenever
the device was pressured. An acquisition is durable work the user asked for -
loader class - so it yields to a slow device only when a viewer would
otherwise wait for it. The arbiter was corrected for this in 0.52.0 and this
path was not, which is what produced those twelve log lines.

**Maintenance is now part of the service time it spends.** Pool rebalance,
scrub and GC read their backends directly rather than through
`StoragePool::get()`, where the timer lived, so the 51.6 MB/s of `macha-maint`
reads that took `sdb` to 91% utilisation on 2026-09-22 never reached the
signal that decides the device is busy. The mechanism was blind to the largest
consumer of the resource in both directions: it could not bound it and could
not see it.

**A loader is visible to maintenance as its own class.** The maintenance busy
decision was `playback_busy || interactive_busy`, fed by clocks that only
`foreground` and `read_ahead` writes touch. An ingest is loader-class and fed
neither, so a node importing 36 GB reported itself idle and handed maintenance
its idle share of the spindle the import was waiting on - with
`busy_bandwidth_fraction: 0.0` already set and unable to help. There is now a
loader activity clock beside the two viewer ones, fed from the loader read and
write paths, and consulted by the busy predicate, all four slice-yield
predicates and the busy-pass wake-up. It is deliberately **not** folded into
the viewer clocks: viewer reserves, the pressure gate and the torrent clamp all
key off those, and conflating them would make an import look like a viewer.

**A viewer between two extents is still a viewer.** "Viewer present" in the
arbiter meant byte credit held at that instant, and playback does not hold
credit between extents - so every gap in a stream readmitted the loader at full
concurrency, and the viewer's next read queued behind the extent write the gap
had just let in. The arbiter now also consults the activity clock over
`maintenance.foreground_quiet`, which is the window the rest of the system
already uses for this question.

**The last number that was a guess about hardware is gone.**
`io_pressure_outlier_ms` (an absolute 2 s) becomes
`io_pressure_outlier_percent` (1000). The absolute figure was unequal as well
as invented: 2 s is 396% of expectation for a 4 MiB write and 8,000% of it for
a 4 KiB read, so the same number meant "mildly slow" for one operation and
"catastrophic" for another. The founding 17.7 s extent write scored 3,505%
against its own expectation and still trips on its first sample, which is the
whole reason a single-sample trip exists beside the moving average.

**An operator can now see what the throttle cost.** `pressure_refusals` joins
`device_pressure_onsets` on `/api/v1/status`. The counter had existed as a
private member since the gate shipped, incremented nowhere and reported
nowhere - which is why "is this node being throttled or is it unwell" could
not be answered during the 2026-09-22 incident. `DataWorkContext::records_activity()`
was dead in the same way and is removed.

**What the audit confirmed rather than assumed**, and what it left open, is
recorded in `TODO/ACTIVE.md`: law 2 has no admission path to a delayed viewer
read; law 1 holds on the hardware (control on NVMe, DATA on the spinner, on all
three nodes) but by configuration rather than by construction; law 4 does not
wedge, though the 150–300% hysteresis band is a latch. Two things stay open -
one monitor covers a whole `StoragePool` rather than one device, and local disk
maintenance is still budgeted from a network bandwidth measurement.

## 0.52.0: The catalogue comes back, and disk pressure means something (development)

Everything here fixes something 0.51.0 broke or got wrong on the live cluster
within the hour. Recorded in the order it hurt.

**Every catalogue route was returning 503 on every node, and all clients
reported "no API".** `catalogue.cpp` committed a resolved catalogue conflict
through the non-exact `mutate()` path, and the tree-backed guard refuses that:
a tree has no entry map to diff, so a commit must declare its change set. It
was the last caller still on that path. Health and authentication answered
normally throughout, which is why the app loaded and had nothing in it. It now
commits through `mutate_delta`, carrying its catalogue root, its garbage
upserts and the standing conflict set explicitly.

**Disk pressure was measured against a number that had been invented rather
than derived.** `io_pressure_target_ms: 50` compared the total time of every
operation against one threshold, so a 4 MiB extent write - 100–200 ms on a
healthy spinning disk - read as pressure. A node declared itself in trouble
nine seconds after boot and stayed there, which held an operator's 36 GB import
to one background lease and about 2 MB/s for an afternoon while nothing was
being watched.

Pressure is now the moving average of **actual against expected for that
operation's size**: `io_pressure_overhead_ms` (25) plus
`io_pressure_per_mib_ms` (120), with pressure above
`io_pressure_slowdown_percent` (300) and release below
`io_pressure_release_percent` (150). A 4 MiB write at 200 ms reads as 40% of
expectation. Setting `io_pressure_slowdown_percent: 0` disables the mechanism.

**A single catastrophic operation trips pressure on its own**
(`io_pressure_outlier_ms`, 2 s). The tests caught this before it shipped: the
17.7 s extent write that prompted this whole line of work moves the ratio from
19% to 237% against fifty healthy samples - *under* the 300% line. The ratio
catches sustained degradation and would have let the founding case through.

**Law 3 is enforced instead of flattened.** "Thou Shalt Not Make The
Ingester/Loader Wait, Unless It Would Make The Viewer Wait." 0.51.0 made the
loader yield whenever the device was slow, with no viewer anywhere. Now the
loader yields only when a viewer is present - waiting for credit or holding it
- and gets its concurrency back the moment the viewer leaves. Speculative work
still yields on pressure alone: it sits below the loader and nobody is waiting
for it. A viewer is never gated by pressure at all.

`device_slowdown_percent` joins the per-node data-resource block on
`GET /api/v1/status`, beside the service time and worst case, because a mean
latency cannot be judged without knowing the size of the operations behind it.

## 0.51.0: The namespace tree is protected from the collector, and a slow disk stops being invisible (development)

**The namespace tree was collectable.** Found on the live cluster six hours
after the cutover: the control-store live set was built from catalogue roots
alone, and nothing walked `namespace_root`. Every tree node holding the
namespace - the nodes that say where every file lives - was, to reachability
GC, an unreferenced control object waiting out its grace, on all three nodes.
It had not bitten only because `garbage_grace_ms` had been raised to 30 days
that afternoon as a migration safety net. That accident was the whole margin.

The retention-release live set now carries every branch, leaf and extent-spine
node reachable from the root, beside the catalogue roots. An unreadable node
marks the whole set incomplete and nothing is released against it, because a
partial live set is exactly what lets the collector delete the namespace. Per
commit, the nodes a new root introduces acquire retention claims as changed
catalogue shards do, found by a parallel walk that never reads a subtree both
roots share and over-collects only in the safe direction.

**A commit replicates the nodes it wrote, not the nodes it touched.** An ingest
was crawling at 1.8 MB/s on a node at 0.5 load and 2% iowait - 2.6 hours for a
36 GB import with nothing saturated. A commit re-chunks the spine, so it put
about a dozen nodes of which all but the changed leaf and its path were
byte-identical to what was already stored, and each was replicated
synchronously to peers 60 ms away to be told they had it. A node already in
the local store is immutable and was replicated when first written; `put` now
checks presence first, and per-commit round trips fall from about twelve to
the changed leaf and its path.

**The replica's "not reconstructible" diagnosis was a default conclusion, not
a measurement.** `diagnose_unreconstructable_locked` checks the chain links and
that each frame is readable, and if both pass it reports "delta replay over N
frames does not reproduce the record hash" without ever replaying. That sent
an operator chasing a tree corruption that does not exist while the real event
was a branch waiting sixteen minutes on reconciliation. The message now says
what was checked. `macha-metadata-dump --objects` gains a real replay that
reconstructs every frame and names the first that diverges; on the live
cluster it reproduced all 25 byte-exactly.

**A torrent can be started on a named node.** `POST /api/v1/torrents/jobs`
takes an optional `node_id`; absent means the receiving node, as before. The
response always carries `node_id`, including for a local add. An unknown or
unreachable target is a 409 with the reason, never a quiet local download.

### A slow disk stops being invisible

**Nothing measured disk service time.** Every bound on DATA work was declared
up front - bytes in flight, concurrent operations, a maintenance bandwidth
fraction - and none was derived from the device. That is how one ordinary
ingest took a node to 91% iowait with single 4 MiB extent writes at **17.7 s**
and twelve aborted client requests, while every byte budget was satisfied. The
bookkeeping was right and the disk was gone.

**`DiskServiceMonitor`** records completion latency of DATA store operations as
an EWMA with hysteresis, fed from `StoragePool`'s `put`, `put_deferred` and
`get`. Two clock reads and a few relaxed atomics per operation, no locks and no
timer thread. It sits on the pool rather than in `LocalStore` because the
contended thing is the physical DATA backends: the control store is a different
device and must not be gated by their pressure, which is exactly what the
2026-09-20 measurements turned on - 3.3 ms on NVMe against 7.8 s on sdb1, same
lane, same workers, same moment.

**DATA admission consults it.** While a device is pressured, loader and
speculative admission for it is held to `io_pressure_min_background` leases.
**A viewer is never gated by pressure**: if the disk is slow, the person waiting
on it gets all of it. Law 3 is kept - bounded, never stopped - so a loader that
is itself the reason the disk is busy drains at a trickle instead of
deadlocking on its own publication.

**And a torrent download yields the spindle too.** This is the half that would
have made the rest prove nothing: libtorrent writes straight to its save path
and never enters `StoragePool` or the arbiter, so gating macha's own writes does
nothing about a download saturating the same disk. Measured on node-c on
2026-09-22: **17 MB/s onto a 9.1 TB disk at 90% utilisation, load 13 on four
cores, with no import running at all.** The session's download rate is now
clamped to `torrent.pressure_download_rate` while the device is defending
itself and restored when it recovers.

Why the signal is indirect and why that is right: the monitor sees only
operations that pass through the pool, so an external writer raises it once
macha's own reads and writes start taking longer as a result. A disk nobody is
reading can be as busy as it likes and starve nothing. Pressure is only
meaningful when there is work to protect, and when there is, that work is
itself the probe.

**Visible, or it may as well not exist**: `device_pressured`,
`device_service_us`, `device_worst_us` and `device_pressure_onsets` join the
per-node data-resource block on `GET /api/v1/status`. The worst case is there
because a healthy-looking mean hides the single 17-second write that breaks a
viewer.

New knobs, both with an off switch that restores the previous behaviour exactly:
`dht.io_pressure_target_ms` (50), `dht.io_pressure_release_ms` (20),
`dht.io_pressure_min_background` (1) and `torrent.pressure_download_rate` (2M).

**Not yet validated against a real saturated device.** The plan's acceptance
wants a DATA-backed route holding under 250 ms p99 through a real ingest, and
the four previous reproduction attempts failed because the synthetic load was
the wrong shape. A live torrent download is the right shape, and that test is
next rather than claimed.

## 0.50.1: What the cutover found in its first two minutes (development)

**The live cluster was re-rooted onto the tree at 12:41Z on 2026-09-22**, all
three nodes, generation 35503 becoming 35504: a 22.79 MiB record becoming
3.97 KiB over 5,221 entries and 473,923 extents. All three computed the
identical record independently - same head, same tree root, same record hash,
on three machines in three countries with no coordination between them. Both
defects below were found by watching the result rather than by reasoning about
it, and both are fixed here.

**A namespace change was not visible as a change.** node-c came back on the
migrated head, adopted the namespace once, and then never saw another: a
directory created on node-e was in node-c's metadata, at the same root, and
absent from its mount. Both witnesses that answer "has the namespace changed"
compared entry maps - `MetadataManager`'s cache witness and
`metadata_namespace_signature` - and under SM14 both maps are empty, so every
change reported as no change. A mount that stops seeing remote writes, and a
catalogue that stops discovering them, silently and permanently. Both now
compare the root, which is what the design was for: the namespace's identity is
already a hash over exactly its content, and comparing two 32-byte roots is
cheaper than the map comparison it replaces.

**Every delta was failing to reconstruct.** Three `local metadata delta
rejected; retrying full record` warnings in the first minute, one per commit.
The replica keeps a delta body only if replaying it reproduces the record byte
for byte, and that replay re-encodes the successor through the delta-versioned
encoder, which reached for the SM13 encoder - which refuses a namespace root.
The fallback to a full record is correct and did its job; it is also not the
point of having deltas. Tree-backed successors now encode as SM14.

Worth noting what these two have in common: neither was a crash, neither
produced a wrong answer to anything that was asked, and neither would have
appeared in a test suite that did not restart a second node and then look at
its mount. The first one in particular was invisible from the node doing the
writing, because that node's FUSE frontend already had the change locally.

## 0.50.0: The namespace can be re-rooted onto the tree (development)

**`macha-namespace-migrate` re-roots one stopped node's namespace onto the
content-addressed Merkle tree, and a node that has been migrated serves and
writes normally.** Measured against node-e's real head on a copy of its state:
**5,201 entries and 468,850 extents, a 22.56 MiB record becoming 3.97 KiB**,
and the whole metadata history collapsing from 23.7 MB to a single 4,180-byte
frame. A stat of `/` through the migrated tree takes **0.069 ms** against the
**56 ms** a namespace write costs today.

Nothing is migrated by installing this. The tool is offline, deliberate, and
run per node with the cluster stopped; until it is run, every node behaves
exactly as it did.

**Every namespace reader and writer now works in either form.** The FUSE
frontend, catalogue scanner, media index, retention claims, the
reachability/GC live set, and all nine filesystem mutations read and write
through one pair of primitives. Each call site states whether it needs stat
data or whole entries, which matters: `file_media_id` hashes the extent list,
so a stat-only read there produces a different id that looks exactly as valid
as the right one.

**Mutations go through a working set rather than the entry map.** A batch has
to see its own earlier edits -- `mkdir /a` then `create /a/b` -- which a map
gives for free and a tree cannot. The overlay is the delta the mutation was
already recording, with `erase_entries` as the tombstone a map cannot express.

**A prefix scan descends.** A directory listing and the catalogue root scan
read the subtree rather than the library, because the tree is keyed by path and
a branch child that cannot contain the prefix is never fetched.

**History replay can rebuild a tree-backed head without asking a peer.** Replay
writes nodes locally and replicates nothing: the commit being materialised
already reached the write floor when it was made, and requiring that again
would make rebuilding a local head depend on peers being reachable.

### Two failures found before shipping, both silent by nature

**Reconciliation would have merged two trees into an empty namespace.** The
three-way merge is path-wise over three entry maps, and a tree-backed snapshot
has an empty one. Merging two empty maps does not fail -- it succeeds, reports
no conflicts, and produces an empty namespace. A reconciliation that deletes
the library and looks like agreement, on a cluster that reconciles around a
hundred times a day. The merge now refuses a tree-backed branch; the manager
materialises all three branches and re-roots the result. A merge therefore
costs what it costs today and is the one operation this work has not made
cheaper. The two manual split-brain repair planners had the same shape and
refuse too.

**`macha-metadata-dump` crashed on a migrated head**, found by rehearsing the
migration against a copy of node-e's real state rather than by reasoning about
it. It now reports a tree-backed record, and with `--objects <path>` it walks
the real tree and times a stat against it -- so the forensics tool still works
on the node an operator is most likely to be worried about.

### What a cutover requires

Every node stopped and converged on one head, the tool run on each, and the
witnesses named with `--witness`: the acceptance format will not encode a write
floor it cannot name replicas for, so the certificate carries the operator's
assertion that these nodes are being re-rooted onto this record. `--expect-hash`
is how the second node proves it computed the same record as the first, and
because the record is a pure function of the converged head, it always will
have. The previous checkpoint, journal, history, heads and acceptance proof are
quarantined under `.pre-migration.<ns>` rather than deleted.

## 0.49.1: The namespace read and written through one door (development)

**Nothing in this release is reachable in production, and that is deliberate.**
0.49.0 added the SM14 record shape; this adds the machinery that a record with
a namespace root needs before one may exist. No snapshot carries a root, so
every path below falls through to the entry map exactly as it did.

**A commit can update the tree instead of re-serialising the library.** The
change set a mutation already carries is applied to the tree -- erase, upsert,
append, in the order `apply_metadata_delta_in_place` uses so the two cannot
disagree. Measured on a 2,520-entry library, one ordinary write rewrites **3
nodes of 102**: the leaf holding the key and the two branches above it.

The property this rests on is asserted rather than argued: the root an
incremental update produces is byte-identical to the root a full rebuild
produces. Sixty rounds of random change sets -- deletes that empty leaves,
value changes in place, inserts landing on boundary keys, some with enough
extents to force an external spine -- each compared against a build from
scratch. Two nodes that reach one namespace by different routes must agree on
its root, or the comparison that replaces `metadata_namespace_signature`
reports divergence that does not exist.

**History replay can rebuild a tree-backed head without asking a peer.** A
record whose history cannot be replayed is the 2026-09-06 outage shape --
durably written, hash-verified, unreadable the moment it leaves the
materialisation cache -- so this was the prerequisite for any SM14 record
existing at all. Replay writes nodes locally and replicates nothing: the
commit being materialised already reached the write floor when it was made,
and re-establishing that here would make rebuilding a local head depend on
peers being reachable.

**The readers that decide what garbage collection may delete read either
form.** `Service`'s retention claims and release set, and
`FileSystem::maintenance_objects_cached`. For these an empty namespace does
not mean "no files", it means "nothing is live" -- the input destructive GC
wants before it deletes. Every `MetadataSnapshotView` the manager hands out is
now gated, so a namespace that lives in a tree cannot reach a reader that has
not been converted; it raises rather than reading as empty.

**Two costs on the FUSE hot path are now stated rather than incidental.**
Existence checks go through a primitive that copies nothing, because path
resolution asking `namespace_entry` would copy a film's 12,500-element extent
list to answer a question about a key. And a stat-only read strips extents in
the map form too, rather than returning a copy of them because this snapshot
happens to be a map.

**One regression was introduced and caught here, and it is worth reading.**
Making `readdir` stat-only broke the manage API, which computes
`file_media_id()` over what `readdir` returns -- and that hashes the extent
list. A stat-only listing does not fail there: it hashes an empty list and
produces a different id that looks exactly as valid as the right one, then
matches no catalogue binding. That is this work's own failure shape from the
other direction -- not "an empty namespace read as no files" but "an empty
extent list read as a file with no content" -- and it is why trimming a read
to stat data needs an audit of what callers do with the entry rather than what
the FUSE path does with it.

## 0.49.0: A record that points at the namespace (development)

**The metadata record can now be a pointer to the namespace rather than the
namespace itself.** SM14 carries the non-entry fields plus a 32-byte
`namespace_root` addressing a content-addressed Merkle tree, in place of the
inlined entry map. On the test fixture the payload is **590 bytes against
434,731**, and it is still 590 for a library twenty times larger, differing in
the 32 bytes it points with. Against node-e's real head the comparison is 590
against 22,525,100.

That number is the whole point of the work. Today the record *is* the
serialised namespace and its identity *is* a SHA-256 over those bytes, so
every commit re-serialises and re-hashes the entire library: 56 ms of CPU per
namespace write on 1.618 TiB, and about 3.1 s at the 100 TB the system claims
to be for. A commit's cost has to stop being a function of how much media the
cluster holds, and this is the format in which it does.

**Nothing authors one, on purpose.** `encode_snapshot` never emits SM14, no
commit path constructs or reads it, and a node that does not know the magic
refuses the payload as `bad snapshot`. This release ships the format and the
tree it addresses as dead code, reachable only from tests. Making it
authoritative is the next stage, and the migration that cuts a live cluster
over to it is the one after that.

**A snapshot carries entries or a root and never both.** Both encoders refuse
the mixed state rather than resolving it: `encode_snapshot` will not drop a
root it has no field for, and `encode_snapshot_v14` will not drop entries it
would leave behind. The failure being designed out is publishing an empty
namespace under a valid-looking hash - durable, silent, and indistinguishable
from a library that was deleted.

**The "missing root" check moved to the reader that holds a node store.**
SM13's decoder proves the namespace is a filesystem by finding `/` in the map.
SM14 has no map, and acquiring a store inside `decode_snapshot` to run a sanity
check would reintroduce exactly the materialisation this removes, so
`attach_namespace` makes the check instead.

The acceptance is a byte-exact round trip. A snapshot with garbage, node
status, identity resets, merge parents, the write floor, the participant
roster, the branch floor and the retention baseline all populated - detached,
encoded as SM14, decoded, reattached - re-encodes to the original SM13 payload
byte for byte, which covers every field without enumerating them. Separately,
and proved by counting store reads rather than asserted: a `getattr` answered
from a decoded SM14 record reads at most `depth` nodes, fetches no extent
node, and never materialises the namespace.

Every section SM8–SM13 writes conditionally is unconditional in SM14. Those
conditions exist to reproduce an older encoder's exact bytes for journal
replay, and SM14 has no older self to be byte-compatible with. The legacy
`metadata_voters` list survives the re-rooting deliberately: retiring a dead
field and moving the namespace out of the record are two decisions, and only
one of them belongs to this work.

The SM14 garbage reserve is bounded by `Reader::remaining()` rather than by
the count in the payload - the same defect the node decoder carried and which
reading it, not fuzzing it, found.

## 0.48.2: Things a node can say about itself (development)

**Timestamps in the journal are UTC and say so.** Every line now reads
`2026-09-21 18:45:44Z` instead of node-local time with no offset. This cluster
spans timezones by design - node-e on CEST, node-f on EEST, node-c on BST - so
every cross-node correlation is a subtraction between two journals, done by
hand, usually during an incident. On 2026-09-21 that cost an hour: `18:45:44`
on node-e and `19:45:44` on a client's screen were the same instant, and only a
recognisable event sequence made it cheap to spot. The operator's ruling the
same day: *"Macha absolutely needs to handle multiple timezones across sites.
They WILL be in different timezones. We should be using hard Zulu, UTC."* The
wire was already unambiguous - everything on it is `*_unix_ms` - so this is
the half people read catching up.

**The block cache reports what it has done, not only how full it is.** `hits`,
`misses` and `evictions` join `used` and `capacity` on the per-node `cache`
block of `GET /api/v1/status`.

Until now `blocks()` was the entire observable surface of that cache and it
counts writes alone, so a cache that had never returned a single byte reported
identically to one working perfectly - on telemetry, on the status API and in
the logs alike. Answering "is it serving anything?" took an hour of manual
measurement against a live node. It matters most where there is least to see:
on a node with `hosts_extents: false` the block cache is the only reason it can
serve media at all, and a dead one there is the difference between an edge node
and a proxy with extra steps.

A read that throws counts as a miss, deliberately: the caller got nothing and
goes to the network either way, and counting it as neither would make a cache
failing every read look idle rather than broken.

The counters are read from the live telemetry sample only, never the persisted
fallback that capacity and usage fall back to. They are monotonic since the
sending process started, so republishing a durable value after a restart would
be a count from a process that no longer exists, and a consumer diffing two
reads would watch them go backwards. Absent is the honest answer when there is
no fresh sample. They are also deliberately **not** summed into the cluster
rollup: an aggregate hit rate lets two healthy storage nodes drown a
storage-less edge node sitting at zero, and that node is the one the number
exists to expose.

**`GET /api/v1/status` names the node that answered it.** `node_id` on the
root, matching the `id` already in `nodes[]`. A client configured with one
address polls this and gets a cluster snapshot in which nothing says which of
those nodes produced the response, so a machine reached by two addresses is
counted as two nodes - live on this cluster, `http://192.0.2.50:7438` and
`https://live-a.example.net` are both node-c. Anything grouping by node
double-counts it, a failover can "move" to the machine it just left, and a node
selector offers the same box twice. `api_endpoint` cannot serve the purpose,
because it is the node's own advertised name, which by definition differs from
the address the client used in exactly the case that matters.

## 0.48.1: What testing 0.48.0 found (development)

Every item here is a defect in 0.48.0 that its own testing exposed, found in
one afternoon of four client sessions exercising the new routes against the
live cluster. 0.48.0 itself is unchanged and stays as released.

**A transcode entitlement is released after five minutes with no stream
activity, instead of being held until the session is erased.** This one
predates 0.48.0 and was merely found by testing it: the entitlement outlived
its own pipeline by `session_idle_ms` - thirty minutes against sixty
seconds - so on a node where `max_video_transcodes` is 1, one client that
crashed, was force-stopped or was reaped in the background closed that node to
transcoding for everybody for half an hour. Measured on node-f on 2026-09-21: 57
session creates, zero deletes, and three separate client sessions refused a
transcode by a node nobody was competing for.

The new `streaming.transcode_entitlement_idle_ms` is clamped into
`[pipeline_idle, session_idle]` rather than merely read. Below the floor it
would fire the instant the engine went; at or above the ceiling the session
outlives it and it never fires at all.

**It is keyed on stream activity, not on control traffic, and that is the
contract clients need.** Polling a session keeps the session alive and is
deliberately not evidence that anyone still wants media, which is the question
the entitlement answers. So: **to hold a transcode slot across a pause, ask for
a stream object inside the window - fetching the playlist is enough and costs
no media bytes.** A viewer paused for longer loses the entitlement and
reacquires it on resume, where it may be refused. The session itself is
untouched: id, position, plan and capability all survive to `session_idle_ms`.
A long pause risks the slot, not the place.

The trade is deliberate and was taken on the operator's decision: a possible
refusal after a long pause, instead of a certain half-hour outage after any
unclean exit. A refusal at resume is visible, attributable and recoverable;
that outage was none of those.

**`resource_limit` carries failure axes at last, and they differ by path.** It
carried none at all, which left the one refusal a client can act on as the one
saying least - the account cap beside it states scope, health and its own
limit. On **create** it is now `scope: node`: no session exists yet, so trying
another node costs nothing and is right. On **update** it is `scope: request`,
because the session already exists here and is still serving its current
generation - walking would mean abandoning something that works to rebuild it
elsewhere, and a client cannot take a session with it. Both carry
`node_healthy: true` and `alternative_may_succeed: true`; on the update path
the alternative is a different instruction against this same node, a remux
instead of a transcode or a lower height.

**Two more fields reach the per-node `playback` block of
`GET /api/v1/status`.** `transcode_entitlement_idle_ms`, so a client can time
its keep-alive against the node it is actually on rather than a hardcoded
guess. And `max_sessions`, the node-wide cap - 0.48.0 published the per-account
half and not this one, which left a client able to say "another screen on this
account is playing" and unable to say "this node is full". Both are additive
under TEL3 and an older node simply omits them.

**The compiled default for `max_sessions` moves 8 to 64**, so it stops
contradicting `max_sessions_per_account` at 32. The two caps are enforced four
lines apart in `reserve_session_slot`, node-wide first, so a per-account cap
above the node-wide one can never fire and `account_session_limit` was dead
code on any node running bare defaults. Three separate client sessions found
that independently on the day 0.48.0 shipped. These are values an operator
configures; the defaults now match `macha.yaml.example` rather than
contradicting it.

**Keep `max_sessions` above `max_sessions_per_account` on every node.**
Otherwise the node-wide limit refuses first and the distinction between the two
429s - which mean opposite things to a client - is lost in the one case it
exists for.

## 0.48.0: A playback session is a resource (development)

**This release breaks the client contract on purpose, and there is no
dual-serve window.** Every node is under our control, there is no fallback to
an older version, and the cutover is all three nodes at once. A client that has
not taken the matching release will not work against a node running this one.

**A playback session stopped being a property of the bearer token.** A `POST`
to `/api/v1/playback/sessions` creates a member every time, and returns `201`
with a `Location`. Two `POST`s on one token are now two live sessions with
different ids, both streaming. Before, the server keyed a session on the
authenticated API session and a second `POST` silently superseded whatever that
token was playing - which is not what `POST` to a collection means, and is why
a client could not hand a viewer's playback from one device to another.

**`GET /api/v1/playback/sessions` lists the caller's own sessions**, under
`items`. This is the piece that unblocks handover: it did not exist, and
without it a client that lost an id could not find its own session again. It
lists that caller's sessions on that node and nothing else - there is no
cluster-wide listing, because a session is a resource of the node producing it.

**The stream moved under the session it belongs to.**

```text
GET /api/v1/playback/sessions/{id}/stream/{token}/{generation}/{name}
GET /api/v1/playback/sessions/{id}/stream/{token}/direct
```

`GET /api/v1/playback/stream/...` is **removed**. The capability stays in the
path rather than moving to a header because it is a capability, not a
credential: media players fetch fragments without application headers.
`playback/status` and `playback/media` are different resources and did not
change.

**The per-account cap ships in the same release, not after it.**
`streaming.max_sessions_per_account` (default 32) bounds what one account may
hold on one node; over it, creation is refused `429` with code
**`account_session_limit`**, `scope: request`, `node_healthy: true`, and both
the limit and the caller's live count stated. This is not an optional extra.
`max_sessions` is node-wide only, and the one-session-per-bearer rule had been
doing the per-account job by accident - removing it without a cap is exactly
the media DoS that governs this design. Transcode entitlements share the cap's
key, so splitting one viewer into several sessions does not multiply them.

**An account-scoped refusal is deliberately distinguishable from a node-scoped
one.** A client classifies failures by scope: a node-scoped refusal makes it
walk the cluster, and an account-scoped refusal is identical on every node it
would walk to. Charging every healthy node it tries turns one account hitting
its own cap into a cluster that looks like it is failing.

**Keep `max_sessions` above `max_sessions_per_account`.** Otherwise the
node-wide limit refuses first and the account cap can never be reached - which
loses the distinction above in the one case it exists for. The shipped example
config now pairs 64 node-wide with 32 per account; the compiled defaults are 8
and 32, so a node running the default `max_sessions` must raise it.

**A superseded generation answers `410 generation_superseded`.** It carries
`scope: request`, `node_healthy: true` and `alternative_may_succeed: true` -
this node is healthy, and a different request against this same node works.
Held back from 0.47.0 until macha-client-core shipped tolerance, because core
maps an unrecognised fragment status to `unknown` and reads `unknown` as
evidence against the endpoint, so emitting it early would have charged a node
that was producing perfectly. It ships with the release that moves the routes,
so no client is ever pointed at a node whose statuses it cannot classify.

Before this, a replaced generation and a segment index that never existed
shared one `404`. Under the new routes a superseded generation stops being
exotic - every regenerate, mode switch and rebuilding seek makes one - so the
old behaviour would have turned a routine event into evidence against a healthy
node. A generation *above* the current one still answers `404`: nothing here
ever produced it.

**Telemetry stops being a positional format.** Every field is now tagged and
length-delimited inside a length-delimited record, the magic moves to `TEL3`,
and there is deliberately no compatibility with what came before: a node
speaking the old format refuses the set outright rather than misreading it.
**Every node must move together.** Each node logs one `persisted telemetry
ignored` warning on first start as the old cache is discarded and rewritten;
it is self-healing and does not recur.

The format it replaces worked between peers of one version and broke across
two, which is the only time a wire format matters. Fields were appended in
order and optional trailing ones were detected by asking whether any bytes
remained - which, in a set of up to 64 records on the gossip path, is the next
record. One added field cost a mixed-version cluster every multi-node telemetry
set it exchanged. Tags also buy smaller packets, since a default-valued field
is now omitted entirely.

**Three fields ride the new format into the per-node `playback` block of
`GET /api/v1/status`**: `max_sessions_per_account`, `pipeline_idle_ms` and
`session_idle_ms`. A client learns them about every node it might fail over to
rather than only the one it is talking to, and stops holding private copies of
this node's configuration. The account's live **count** is deliberately not
there - it is the most perishable number this API carries and that payload is
cached - so it appears only where it is computed live: on creation, on the
listing, and on the refusal.

**Security review of the whole `/api/v1/playback` prefix**, with four fixes:

- **The session control routes had no ownership check.** `GET`, `PATCH` and
  `DELETE` looked a session up by id and acted on it without asking who was
  calling, so any authenticated account that learned an id could read, re-seek
  or delete another viewer's session mid-film - and free their cap slots.
  Latent before, because an id was only ever known to the client that made it;
  practical now that a listing hands ids out. All three check ownership and
  answer **404, not 403**: whether an id exists here is not something one
  account learns about another.
- **Ownership was silently dropped by every session replacement.** A subtitle
  change, a fast-path seek and a mode change each replace the session record
  field by field, and none carried the new `account`. A replaced session
  stopped counting against the cap, so a subtitle change was a way to launder
  sessions past it.
- **The authentication exemption and the router disagreed about what a stream
  URL is.** The exemption matched `/stream/` anywhere after the session id
  while the router required it as the next segment - a path exempt from the
  bearer but routed elsewhere is an authentication bypass. Both now call one
  `parse_stream_route`.
- **Idempotency keys were a global namespace.** Any account could occupy
  another's key (`retry-1` is not hard to guess) and turn its legitimate retry
  into a `409` - a targeted denial of the retry path, which is the path a
  client is on when something has already gone wrong. Keys are now scoped per
  account.

**The stream token is compared in constant time.** It is a capability, so
`std::string`'s `==` was a secret-dependent branch. Remote timing exploitation
across a network against 256 bits of hex is not a practical attack, which is
why this was recorded rather than rushed, but the compare costs the same either
way.

**`GET /api/v1/playback/status` exposes node aggregates to any `media_viewer`**
- session count, transcode load, cached probe bytes, and now the cap limit.
This is a deliberate disclosure, accepted for a household system and useful to
clients, recorded here so it is a decision rather than a discovery.

**The shared codec stops copying what it only reads.** `view()` and
`view_bytes()` return a borrowed span rather than a `Bytes`; `raw()` and
`bytes()` keep copying, because plenty of callers hand the result onwards and
a span into an RPC payload must not outlive the decode - the borrow is opt-in
at the call site that knows its own lifetime. `string()` went through an
intermediate `Bytes` and copied twice, which is not free across the thousands
of names in a metadata snapshot. Telemetry decode now borrows throughout: at
up to 64 records, one allocation per record became none. What owns its storage
and outlives the buffer still copies once, into the thing that owns it.

## 0.47.0: How fast this node is actually producing (development)

**A client can now tell whether a handover would close the gap before the
viewer reaches it, from one response.** `stream.production` is on the playback
session payload beside `stream.look_ahead_ms`, with four fields:
`produced_ms` (media produced by this generation, which is also the production
frontier), `producing_ms` (the encoder time it took), `produced_age_ms` (how
long ago the last fragment landed) and `producer_parked`. Absent for direct
play, which has no pipeline and therefore no rate.

The rate is `produced_ms / producing_ms`, and the wait for a join at position
`P` is `(P - produced_ms) / (rate - 1)`. The pair is raw rather than a computed
rate: a rate produced here would carry this node's smoothing and this node's
window, and the client making the handover decision needs to choose both. One
response answers it, so there is nothing to poll and nothing added to a
viewer's critical path.

**`producing_ms` is not wall clock, and the difference is the entire point.**
The producer runs to `max_ahead_segments` beyond demand and then blocks on the
gate, so a viewer watching at normal speed keeps it parked for most of the
generation's life. Elapsed time would therefore read about 1.0x however fast
the encoder is -- and 1.0x is read as "cannot outrun realtime", which refuses
exactly the handovers that would have succeeded. The Web Client measured 1.49x
on this hardware by pulling fragments flat out; this field reports that same
figure for a viewer watching normally. `producing_ms` accumulates only the
intervals in which the encoder was running, measured as the gap between one
publication returning and the next beginning, so the wait is structurally
outside the total rather than subtracted from it.

**The two figures cover the same fragments, including the first.** Timing only
the gaps *between* publications would have measured n-1 fragments while
counting the media of n, overstating the rate by n/(n-1) -- 2x at the second
fragment, which is when a handover decision actually gets made. Including the
first charges pipeline start-up to the rate, so it reads low early and settles
as the generation runs. That bias is deliberate and in the safe direction:
understating costs a handover that is deferred, overstating costs a viewer
stalled on a promise the node could not keep.

`producing_ms` is `0` until the first fragment lands, and means "no reading
yet" rather than an infinite rate. `produced_age_ms` is an age measured on the
node rather than an instant, so a client's confidence decay does not depend on
its clock agreeing with ours; read with `producer_parked`, because a large age
otherwise cannot distinguish a wedged pipeline from one comfortably ahead and
waiting for its viewer.

Documented in `docs/streaming.md` under "How fast this generation is
producing".

## 0.46.3: The laws the code already obeyed (development)

**Three laws order every scheduling decision in this system and none of them
were written down anywhere a reader could reach.** They were stated once, in
`TODO/ACTIVE.md`, a backlog file whose own header warns it will mislead anyone
who reads it as guidance. Meanwhile the source cites them by number as settled
authority: `src/retained_memory.hpp:212` ("Governing law 2 is that the viewer
never waits"), `src/config.hpp:333` ("governing law 1, as a data structure"),
`src/fuse_frontend.hpp:491`, `tests/test_foundations.cpp:1115`. A contributor
who hit "governing law 1" in a header had nowhere to look it up. Zero
occurrences across `docs/` and every root document.

They now open `ARCHITECTURE.md`, above the design boundary, with the numbering
intact, alongside the four self-healing disciplines that had the same problem
and lived only in a dated plan file.

**The laws do not simply rank, and saying so is the substance of the section.**
Law 3 is subordinate to law 2 -- that is what its second clause is for, and why
loader work yields to a viewer rather than negotiating with one. Law 1 is not
subordinate to law 2: it is a floor law 2 may not eat through -- control's
reservation is set aside first, not carved from the viewer's share. A node serving viewers perfectly while unable to answer `ping` has
broken law 1, and peers who cannot see how well it was doing will record it as
dead. So the resolution order is law 1's floor reserved first, law 2 taking
priority within what remains, law 3 governing the rest.

**Named at the point of application** rather than stated once and left to be
spotted. The three `runtime.*_memory_reserve_bytes` settings are the laws
expressed as memory, which reframes sizing them as a decision about which class
of work is allowed to fail first. The fast-control allow-list is law 1 on the
RPC path. The DATA priority ordering is laws 2 and 3 as an execution order. The
durability-token probe is discipline 1, the recovery-resolution table
discipline 3, the retry budgets discipline 2, snapshot composition discipline 4.

**The two places a viewer genuinely waits are now labelled as the bounded
exceptions they are**: a request past the produced frontier, bounded by
`stream.look_ahead_ms`, and a held segment, bounded by `segment_timeout_ms`.
What makes them lawful is that the work in front of the viewer is its own.
Writing them down stops them being cited as precedent for a third.

`CONTRIBUTING.md` leads with a review gate built from the laws: a change to
scheduling, admission, priority, retry or recovery states which law it serves
and which discipline it follows.

**Five factual defects fixed.** `docs/configuration.md` had a corrupted
paragraph, the sentence describing `publication_quantum_bytes` split in half by
an unrelated paragraph spliced into its middle. `SECURITY.md` named
`<state_path>/genesis-root-password` for the generated root password, where
`src/users.cpp:716` writes `initial-root-password` -- anyone following it during
a recovery would have found nothing. `SECURITY.md` also claimed a metadata
minority refuses mutations rather than creating a second namespace history,
which is the opposite of the write-floor model documented everywhere else. Both
role tables omitted `view_status` and claimed every role implies `media_viewer`
as the only implication, where `src/users.cpp:150-157` has a two-step chain
ending at `view_status` -- the mechanism for exposing cluster health to an
unauthenticated client, previously undocumented. `docs/catalogue.md` described a
superseded `202`-on-miss path for the media profile, which resolves in the
foreground and returns `200`; `docs/streaming.md` had it right, so the two files
disagreed.

Also corrected: the cluster protocol version, documented as 20 in three places
against `src/net.cpp:23` at 21, and `SECURITY.md`'s "transport v7" naming a
versioning scheme the handshake no longer has.

**Removed.** A release-assembly log from 0.18.2 standing in for
`VALIDATION.md`, rewritten as the invariants the suite pins down. Version
archaeology throughout ("Before 0.41.0", "Until 0.32.11", "Since 0.29.0", a
`0.19 implementation` heading, a migration-from-0.18 section). Dated incident
measurements kept in place of the rules they were evidence for. Legacy config
keys still parsed are documented as aliases without the backstory.

**One gap documented rather than fixed.** `viewer_weight` and `loader_weight`
are validated only as 1..10000 independently
(`src/config_base.cpp:158-160`), so `viewer_weight: 5` with
`loader_weight: 95` is accepted and inverts law 2: a bulk import outranking
playback on the same node. `docs/configuration.md` now warns. Rejecting the
inversion in `validate_config` is the other half and is not in this release.

Documentation only. No behaviour changed and no code touched.

## 0.46.2: The budgets a node will admit to (development)

**A client had to guess how long this node would take, and guessed low.** Core
carried `GENERATION_ATTEMPT_BUDGET_MS = 12000` against a hardcoded guess at our
`startup_timeout_ms` of 15000, so it abandoned a node three seconds inside that
node's own entitlement -- not occasionally, structurally, on every attempt that
ran long. Measured on 2026-09-18 on `tmdb:episode:7203311`: a seek took the
fast path in about a millisecond, the container seek cost 39 ms, and the first
fragment took 11,672 ms because it was 4K HEVC re-encoded to H.264 in software
on a Pi. Comfortably inside our bound. The client failed it anyway, deleted the
generation that landed 1.4 s later, and failover started the identical encode
on the other node. The viewer got a failure screen instead of a wait and the
cluster did the work twice.

Two `uint32` fields on `NodeTelemetry`, surfaced on the per-node entries of
`GET /api/v1/status` in a `playback` object beside `runtime`:
`startup_timeout_ms` and `segment_timeout_ms`.

**Why there and not on the session payload**, which is where `look_ahead_ms`
lives and was the obvious precedent: a client needs these for every node it
might fail over to, not only the one it is playing from, and it needs them
*before* the request they bound. It cannot learn a startup budget from the
response it is timing out on, and a node it has never used would never send one.
The cluster status payload already describes every node and a client already
reads it; these join `load1` and `cpu_cores` there as one more self-reported
fact.

**What the server does not do is compute a cluster-wide figure.** It has no
data to: telemetry carries no peer's streaming configuration, so a node asked
for the worst case across the cluster would be inventing one about peers it
cannot see, and it would be stale the moment any of them reloaded. Relaying a
node's own statement is not the same act as aggregating, and the aggregation
belongs to the only party that knows which nodes it might use.

**Absence means the node cannot say, never a default.** A node predating the
field omits them, and so does one with `streaming.enabled` false, which will
not honour a playback budget it does not run. A client must fall back to its
own conservative bound rather than read a missing field as zero -- a default
would be indistinguishable at runtime from an answer, which is the mistake the
0.46.0 seek work exists to correct. The two are also all-or-nothing on decode:
a record carrying only the first is treated as carrying neither, rather than
pairing a real startup budget with a fabricated segment one.

**A latent flaw this change exposed, and did not cause.** A telemetry set
concatenates its records with no per-record length, so a decoder reading an
optional trailing field cannot tell "this record ends here" from "the next
record begins here". Gossip sends up to 64 records per set
(`src/cluster.cpp:1146`), so during any rolling upgrade that adds a telemetry
field, a multi-record set from the other version misparses and is dropped
whole. Every telemetry field addition has had this property; adding these two
is what made it visible, as a one-off `persisted telemetry ignored: blob too
large` on each node's first start, after which the cache is rewritten in the
new format and the warning does not return. Both nodes were taken to 0.46.2
together to close the window rather than left mixed. The fix -- length-delimit
records within a set -- is its own change with its own compatibility cost and
is not in this release; it is recorded in `TODO/ACTIVE.md`.

Also in this release: the `/api/v1/health` comment claiming the route carries
no version was stale. It has carried one since 0.42.1, deliberately -- reading
what a node is running without a token is how every on-box check and deploy
verification is done -- and the recorded client contract said the same wrong
thing. Both now describe the route as it behaves, and the rule that still holds
is stated separately: no node identity, no topology, no configuration.

## 0.46.1: The profiles a restart used to throw away (development)

**A media profile computed but not yet published was discarded on shutdown.**
`PlaybackManager::stop()` requests the publisher thread to stop and joins it;
the publisher's loop broke out on the stop token without draining
`pending_profile_publications`, and nothing else drained it. Every restart
therefore threw away the profiles probed in the seconds before it, and the next
play of those titles paid for a full foreground container inspection again --
the `immutable profile miss` path the profile cache exists to avoid. Both of
the 0.46.0 deploys did exactly that.

The publisher now drains what remains on the way out, through
`put_media_profiles()` so the whole queue costs one catalogue commit rather
than one per entry and shutdown stays prompt. A failure there is reported
rather than retried: shutdown is not the place to fight a transient CAS
conflict, but a profile lost this way is silent repeated work and should say so.

**Known limitation, stated rather than papered over.** The drain is
best-effort on a multi-replica node. `Service::request_stop()` calls
`node_.cancel_outbound_calls()` before `streaming_->stop()` runs, so a commit
needing a peer is attempted after outbound RPC has already been closed. Moving
the drain earlier to beat it is not safe -- `request_stop()` is the only thing
that cancels those RPCs, so blocking a commit there could hang shutdown on an
unreachable peer. It is deterministic on a single-replica node; on the cluster
it now logs `profiles lost at shutdown count=N` instead of losing them
silently. Making it deterministic needs a shutdown-ordering change or a
persisted queue, and neither is this release.

**Three tests were asserting a result they had not waited for**, and were
failing roughly one full-suite run in four on node-e -- always a different test,
which is what made them look like noise rather than the four distinct races
they were. None is a product fault: in each case the node refuses correctly and
names why.

`wait_metadata_writable()` is the shared helper they were missing. Membership
convergence is not write readiness: a node can see every peer and still be
forming its metadata replica set, or be read-only behind a write-floor policy
mismatch, and a mutation is then refused with `metadata replica set forming:
waiting for bootstrap checkpoint survey` or `metadata commit durability floor
unavailable`. The floor is what to wait for and the node already publishes it
as `MetadataClusterStatus::write_available`. Applied to
`test_established_metadata_floor_ignores_misconfigured_peer` and both write
sites in `test_replication_policy_change_on_restart`.

`test_catalogue_sync_search_and_artwork_gc` waited on
`status.artwork_objects == 1`, which counts what a node's *catalogue* knows
about; the bytes behind it are a DATA object the node may still be fetching. It
now waits for the fetch rather than for the count that precedes it.

Verified by twelve full-suite runs on node-e, where the same loop had previously
produced failures in three runs out of twelve. Four other tests share the
`metadata replica set forming` race and are not fixed here; the helper they
need now exists.

## 0.46.0: A seek goes where it was asked to go (development)

**A seek no longer starts after the position it was asked for.** A remux seek
started *later* than the request, by up to 9.3 s, always forward: the planner
discarded every keyframe earlier than the request and took the first survivor.
The content between the request and that keyframe was in no generation at all.
No client could recover it. For a viewer seek that is a skipped scene; on the
reaped-session recovery path, which rebuilds a generation at the position a
viewer has actually reached, it deletes content mid-playback.

Measured on 2026-09-17 against node-e and node-f, remux, a 3,951,957 ms title:
asked for 2,027,092 ms the node started at 2,028,903; asked for 908,791 it
started at 918,085. The alignment is deterministic - asked for 2,926,000 the
node returned 2,934,933 to 147 consecutive requests over 33.3 s - so a client
bound that rejects a start more than one segment ahead cannot make progress.
That is how this became a livelock rather than an inconvenience. It was
confirmed independently of any server log: the browser's media element reported
the replacement generation's duration as 3,033.9 s against a title of 3,951.957
s, a difference of 918.057 s matching the reported start to within rounding.

**The rule.** The server does what it is told. It does not change the mode a
client asked for, and it does not move the position a client asked for. Where a
mode cannot begin a stream at the exact position requested, the response says
so explicitly instead of relocating the request and reporting the relocation as
though it were what was asked for.

**Three flat fields on the playback session payload**, present on create and on
every `PATCH`, all milliseconds on the title's timeline:

- `seek_ms` - where the generation's media actually begins. This is exactly
  what the field has always meant, so no existing client changes behaviour.
- `seek_offset_ms` - how far into that generation the requested position sits.
- `seek_requested_ms` - the position the server honoured, after clamping to
  `[0, duration - 1 ms]`.

The invariant is `seek_ms + seek_offset_ms == seek_requested_ms`, exactly, in
integer milliseconds, with no tolerance and no rounding slack. `seek_offset_ms`
is never negative, so a generation always contains the position asked for.
`seek_requested_ms` exists because an exact invariant is only useful if a client
can act on it being violated, and without it a client cannot distinguish a
violation from an ordinary clamp near the end of a title - those want opposite
handling. Core's phrasing for the rule it keeps rediscovering: an unanswered
question must not read as an answer.

Per mode: transcode is exactly the request with a zero offset, because the
encoder can start on any frame; remux is the last keyframe at or before the
request with the remainder in the offset, because a stream copy has no decoder
and an fMP4 fragment's first sample must be a sync sample; direct is the request
with a zero offset, because there is no generation. The offset is zero exactly
when the mode can be frame-accurate, and a client that wants a cheap,
exactly-aligned seek asks for a position that already is a keyframe.

**The transcode paths stop snapping entirely.** They snapped forward to spare
the decoder its pre-roll on slow software decode. The pre-roll is still paid -
the decoder seeks back to the preceding keyframe and discards frames before the
origin - but it is the price of asking for a non-keyframe and it is the
client's to pay, whereas snapping lost content. `nearest_keyframe_at_or_after`
is gone.

**The mode is never substituted.** An earlier draft of this work had remux fall
back to transcode where no keyframe at or before the request existed. The
operator rejected that outright, and correctly: it is the same second-guessing
as moving the seek, and it would trade picture quality and CPU for a case the
client did not ask about. Where the index names no keyframe at or before the
request, the baseline is 0 and the offset carries the whole request - a
decodable stream's first sample is necessarily a sync sample, so a copy can
always begin at the beginning; the index simply did not name it. In practice
unreachable, since a file's first frame is virtually always indexed; it exists
so the invariant needs no escape hatch.

**Two diagnostics this investigation needed and could not have.** The keyframe
index's shape is now logged on a plan that succeeds, not only on one that is
rejected: entries, longest gap, median gap. `video_keyframe_seconds` reads the
demuxer's index, which for Matroska is the Cues, and Cues are not obliged to
name every keyframe - so an observed spread is an upper bound on the true GOP,
and offsets clustering well below the indexed gaps mean the Cues are sparse
rather than the GOP long. Separately, the seek fast path declined silently:
across a whole day on node-e there were zero `seek fast-path` lines and nothing
recorded whether `seek_only` was false or `reseek_hls_vod` declined. Both now
name the failing precondition.

Still open, found by this work and not fixed in it: the seek fast path is never
taken on the live cluster, and `indexed_plan`'s 90 s fragment and tail bounds
are whole-file, so a sparser GOP anywhere in a long title can reject a seek
point that would play perfectly well. The transcode branch of `reseek_hls_vod`
already carried a comment warning of exactly that; it was never applied to the
remux branch. Named as a decline reason rather than asserted as the cause - the
diagnostics above will settle it. Measured cost while it is broken: 147
`session-update` calls in 34.7 s, 34.68 s of cumulative server time, ~4.2/s on
a node also serving viewers, none of them individually slow.

## 0.45.0: The look-ahead the node actually has (development)

**The playback session now says how far ahead of the viewer it is producing.**
`stream.look_ahead_ms` is on the session payload from `POST
/api/v1/playback/sessions` and every `PATCH` of one: how far past the fragment
a client last requested a viewer may arrive and still find media already
produced. It is `null` for direct play, which has no pipeline and therefore no
frontier.

It was not knowable before. The producer runs to `highest_requested +
max_ahead_segments` and then parks, and `segment_hold_window` is deliberately
the same distance, so that product is the line between a request that is held
and one that is refused at once. Neither number was on the wire, and neither
was in `docs/configuration.md` either, so a client had nothing to bound itself
against except the defaults. A client that hardcoded 8 and 4000 against a node
configured with `max_ahead_segments: 4` would believe it had 32 s of
authorised production ahead of the frontier when it had 16, and would sit
refused at the frontier for the difference.

**That is the general case, and it is not what the bug behind this release
was.** On node-e, where the freeze was measured, `max_ahead_segments` is
explicitly 8 and `segment_duration_ms` 4000, so the client's assumed constant
was correct and the frontier really was 32 s wide. The client used the right
number and arrived past the frontier anyway. Those call for different fixes -
"the client had the wrong constant" is fixed by putting the value on the wire,
"the client arrived past a correctly-read frontier" is fixed in the client's
recovery path - and both were needed. Recorded because the first draft of this
entry conflated them, and the distinction is the more useful half.

The bug: a client recovering a reaped play session created a replacement, held
it 28 s while the viewer played out its buffer, and then asked for the fragment
at the position the viewer had reached. Measured on node-e at 12,749 ms of frozen
picture. Nothing was wrong with the node. Creation already starts the pipeline
- `create` calls `start_pipeline` before it answers, and blocks on the first
fragment, 1,924 ms in the captured trace - and the generation was still warm
after the hold. But warming fragment 0 authorises production only as far as
fragment 8, the viewer arrived past that, and the node encoded its way forward
at roughly real time: 6.27 s and 7.59 s for single fragments, refused with
`reason=hold_timed_out` in between.

Reported as a derived duration rather than as the two knobs on purpose. A
count and a duration are two numbers the client has to multiply and then keep
in step with ours, and the derived figure stays meaningful if this bound ever
stops being counted in segments.

**`docs/configuration.md` now documents the fragment-production knobs at all**
- `segment_duration_ms`, `max_ahead_segments`, `segment_hold_window`,
`segment_memory_bytes`, `max_session_holds` and `max_concurrent_holds` - with
what the look-ahead is, why the hold window matches it, and that
`hold_timed_out` is a retryable `500` with `Retry-After: 1` rather than a
`404`: the playlist has already promised the fragment exists, and a `404`
invites an intermediary to cache the absence.

Nothing about production timing, admission or the transcode entitlement
changed. This release adds a field and a page of documentation.

## 0.44.0: The bytes that never needed to be on the wire (development)

**The HTTP server compresses what it sends.** It did not, at all: there was no
`Content-Encoding` on any response, and the `Accept-Encoding` every browser
sends on every request was parsed into the header map and then ignored. A web
client bundle and a catalogue listing both went out in full, on every request,
including to clients on the other end of a WAN link.

Text responses are now gzipped on a lane worker - JSON from the API, and the
client's HTML, CSS and JavaScript. Typical listings and bundles fall to
between a quarter and a third of their size. Compression happens on the
compute pool and never on the reactor, which may not do CPU work on a
socket's behalf; by the time the reactor writes the headers the body is final
and `Content-Length` is already the compressed length.

**Media is deliberately untouched, and that is the point.** An extent, a
transcoded fragment and a direct-play range are already compressed, they are
served through a body source rather than a byte buffer, and the reactor sends
them straight from resident memory with no copy and no pool hop - the path
0.43.0 exists to provide. Only a complete in-memory body of a compressible
type is ever eligible, so that path is bit-for-bit what it was. Ranged and
`304` responses are excluded outright, images, fonts and wasm by type.

For the web client, a precompressed file beside the asset (`app.js.gz` next to
`app.js`) is preferred and costs nothing per request; where the build produced
none, an asset up to `compression_max_asset_bytes` is compressed on demand
instead, so a node gets the win without waiting on a client release. The two
representations never share an entity tag: one tag for two different bodies
lets a cache hand a client bytes it cannot read and makes a `304` a lie. The
API's own `rev-N` tags are left exactly alone - those are `If-Match`
concurrency tokens a client sends back on a write, not cache validators, and
the suffix convention other servers use would have corrupted them. Every
compressible response carries `Vary: Accept-Encoding` whether or not it was
compressed.

All of it is configurable under `catalogue.api`: `compression`,
`compression_min_bytes`, `compression_level` and
`compression_max_asset_bytes`. A node behind a proxy that already compresses
sets `compression: false`, which is a supported deployment rather than a
degraded one - some nodes are exposed directly and some are not, so the server
has to be correct either way. `responses_compressed` and
`compression_bytes_saved` in the diagnostics route say what it is doing.

## 0.43.1: The namespace stops paying for slots it never fills (development)

**A decoded namespace no longer carries up to 2x allocator slack in its extent
vectors.** `entry(Reader&)` filled each entry's extent list with `push_back` and
no `reserve`, so every vector sat wherever geometric growth had last doubled it.
Measured on node-e (1.618 TiB of library, 4,808 entries): **610,567 extent slots
holding 424,222 extents** - 10.4 MB of empty slots in a 36 MB snapshot. That
slack is permanent rather than transient, because the current and committed
materialisations are pinned in the replica's cache and exempt from its eviction
budget (`src/metadata.cpp:3203`), so it is resident on every node for as long as
the head is the head.

Decoding now reserves exactly, bounded by what the remaining input could
actually contain (49 encoded bytes per extent) so a forged or corrupt extent
count sizes nothing. The decoded snapshot fell from 36.2 MB to 25.8 MB, a
**28.8% cut in decoded namespace residency**, which at the 100 TB design target
is roughly 640 MB per node. No encoding changed, no format version moved and no
migration is involved: the same bytes decode to the same snapshot, in less
memory.

`macha-metadata-dump --stats` now also reports what a head actually costs -
decoded bytes, encoded payload, extent slots against extents in use, the
relevant `sizeof`s, and bytes per TiB of library - and `snapshot_resident_bytes`
is exposed from `metadata.hpp` so the tool charges exactly what the
materialisation cache charges. This is the measurement behind Stage A of
`TODO/archive/2026-09-17-namespace-merkle-root-plan.md`, which the same numbers say is
still the load-bearing work: residency remains linear in the size of the
library and whole-library on every node, including the ones that store no
extents at all.

**The test suite no longer loads whatever plugins happen to be installed on the
build machine.** An ordinary test wants no subsystem plugins at all, and
`test_support.hpp` left `plugin_path` unset to say so. Unset does not mean "no
plugins": `normalize_config()` fills an absent `plugin_path` with the installed
directory, so every test process resolved it to `/usr/lib/macha/plugins` and
loaded the deployed build rather than the build under test. It went unnoticed
for as long as the two matched; bumping node-e to 0.43.1 made the suite log
`plugin=0.43.0 core=0.43.1 ... refusing to load (partial deploy?)` and exposed
it. Test configurations now set an engaged but empty path, which is the only way
to say "builtin subsystems only".

The quickstart now names the build dependencies as a copyable command per
distribution - Debian/Ubuntu, Fedora and macOS (Homebrew) - instead of describing
them in prose and leaving the package names to the reader.

## 0.43.0: The HTTP server without a thread per connection (development)

**The API is served by one reactor thread that owns every socket and never
waits, two bounded pools that only compute, and continuations for the
requests that used to block.** Until now the server was sixteen worker
threads, and a worker was spent on every kind of waiting the server did: a
kept-alive connection idling for up to 15 s between requests, a held segment
request waiting on the encoder, a slow viewer draining a multi-megabyte
fragment over the WAN, a direct-play range fetched from another replica.
Only running a handler was work. Three client families each holding one
idle connection took most of the pool; one deeply prefetching player could
take all of it; and when the pool was gone the node stopped answering
`/api/v1/health` and `/api/v1/status`, which is exactly the shape of the
unexplained 10 s Status response of 2026-09-13. Plan and reasoning:
`TODO/archive/2026-09-15-http-server-reactor-plan.md`.

What changed, in the order a request meets it:

- **Sockets are non-blocking and owned by one reactor** (`macha-http-io`),
  a `poll()` loop with a per-connection state machine: reading, dispatched,
  deferred, writing. An idle kept-alive connection is a descriptor and a
  small struct. The keep-alive rules, `413`, `OPTIONS`, CORS headers and
  `Content-Length` framing are unchanged; `catalogue.api.max_connections`
  (default 1024) replaces `max_queued_connections`, which is still read.
  Pipelined requests are parsed out of the bytes already received rather
  than waited for.
- **Handlers run on a compute pool in two lanes.** The data lane
  (`catalogue.api.workers`, 16) runs catalogue, playback and web-asset
  routes and every body read that can block on a disk or a replica. The
  control lane (`catalogue.api.control_workers`, 2) runs health, status,
  session and account routes, so a node saturated serving fragments still
  says what is wrong with it: governing law 1 as a data structure rather
  than a hope. A lane with `max_queued_requests` (256) waiting answers
  `503 overloaded` with `Retry-After: 1` instead of queueing without bound;
  the body carries `service: macha` and `status: busy` alongside the error
  envelope, so a client confirming an endpoint by its health body can tell
  a busy node from a host that is not Macha at all.
  The handler contract is untouched: every route is exactly the code it was.
- **Streaming bodies are pumped, not pushed.** A resident body -- a
  transcoded fragment in the segment store -- is sent straight from memory
  with no copy and no pool hop (`HttpBodySource::resident()`). Any other
  body is read a chunk at a time on the data lane into a per-connection
  staging window of `staging_chunks` (2) × `stream_chunk_bytes` (256 KB)
  that the reactor drains as the client's TCP window allows. A viewer that
  stops reading costs two chunks and an fd; a client that closes mid-body is
  noticed on the next pass and its body source released. The number of
  simultaneous fragment sends is bounded by bandwidth and memory, not by a
  worker count: the sixteen-sends-in-progress limit is gone.
- **A held segment request costs no thread.** The playback handler asks the
  segment store for the object and, in the same locked step, subscribes to
  the next publication if it is absent (`MediaSegmentStore::
  object_or_subscribe`); it then returns an `HttpDeferral` -- a waker, a
  deadline, and the admitted hold -- and the server parks the connection.
  The store's publication fires the waker, the reactor re-runs the handler
  with `HttpRequest::resumed` set, and the hold is released with the answer
  or with the connection, whichever goes first. `streaming.
  max_concurrent_holds` rises from 8 to 64: it was rationing threads, and
  now it is the fairness and memory bound the 2026-09-08 plan said it should
  become. The admission policy is byte-for-byte what it was.
- **The rule that makes one thread safe is structural, and checked.** The
  reactor's connection state cannot name a handler, a body source, a
  `ReadHandle` or the authenticator; the only pool-filled memory it sees is
  through a pump. It takes one mutex (the inbox's, for a push or a pop) and
  logs only at startup and on accept failure. If anything on it ever sleeps,
  `reactor_stalls` in `GET /api/v1/status/diagnostics` counts it within one
  pass, with the longest pass in milliseconds beside it. A test proves the
  counter works by doing the forbidden thing once on purpose.
- **Diagnostics for the server itself**, under `diagnostics.http`: reactor
  passes and stalls; open, idle-keep-alive, writing and deferred
  connections; staged bytes; requests served, deferred, refused for overload
  and slow; and per lane, workers, busy, queue depth, peak depth and longest
  queue wait. A handler slower than `slow_request_threshold_ms` (1000) is
  logged with its route from the pool -- the instrumentation the Status
  item offered and never built.
- **`X-Robots-Tag: noindex, nofollow` on every response.** A node can
  advertise a public endpoint and everything it serves is a private
  library; the web client's own robots meta tag covers HTML and nothing
  else. Not a security control -- the session gate is that.

Nine new socket-level cases in `tests/test_http_server.cpp` cover the
promises: a body read blocked on one connection delays no other; a blocked
data lane leaves the control lane answering and refuses beyond its queue;
two clients that stop reading do not delay a third's 4 MB body on either
the pool or the resident path; two hundred idle kept-alive connections cost
nothing but descriptors; a client that closes mid-body releases its source
within a pass; a deferred request is resumed when woken and at its
deadline; the stall watchdog counts a sleeping pass exactly once; HEAD and
pipelined requests share one connection. One existing case changed meaning
rather than being deleted: `test_http_keep_alive_sheds_connection_under_
backlog` asserted that an idle connection had to be closed to free the
worker a second connection was waiting for; it is now
`test_http_idle_keep_alive_connection_costs_no_worker`, and asserts the
second connection is served while the first keeps its keep-alive.

**Two suite failures that had been called "known flakes" are fixed, with
their causes written down** (`TODO/archive/2026-09-14-test-suite-must-be-deterministic-plan.md`,
step 3). `IngestManager::ensure_namespace_parents` now treats `EEXIST` from
`mkdir` as the directory existing and re-checks it: two concurrent imports
into a scanner root, series or artist directory that did not exist yet both
saw ENOENT and both created it, and the loser's job failed with the bare
message "exists" -- 2 in 6 runs on node-e, and reachable in production by any
two imports at once. And
`test_concurrent_reads_during_divergence_produce_one_reconciliation` no
longer runs two `Service`s, whose maintenance loops reconciled the divergence
the test had just created before or during its readers (10 in 40 on node-e;
0 in 40 after); it runs bare runtimes and one `MetadataManager`, which is
the unit its claim is about. A third case surfaced by the first clean
full run, `test_edge_node_never_owns_and_its_writes_land_on_owners`, asserted
that two observers agree on placement before their capacity views had
converged through gossip (2 in 30 on node-e); it now waits for the inputs it
depends on. Neither fix retries anything.
A fourth, `test_three_node_cluster`, hung 1 in 10 and was caught with gdb: a
real transport deadlock, described next.

**A peer going away could wedge metadata publication for good.** The RPC
writer loops (outbound `PeerConnection` and accepted `Session`) exit when
the reader marks a connection broken, and on that exit they left their
queue behind: only an explicit `close()` failed the queued frames'
promises, and a peer that simply disappeared never called it. A
`notify()` queued in that window waited on `future.get()` forever -- and
`accept_metadata_commit` announces under `MetadataManager`'s mutation
mutex, so every later metadata mutation on that node queued behind a
frame to a dead peer. Both writer loops now abandon their queue on every
exit, releasing each waiter with an error, and `notify()` stops waiting
the moment the connection is unusable and never waits beyond five
seconds. Dropped opportunistic cache and promotion writes are logged at
debug with their reason.

New configuration under `catalogue.api`: `control_workers`,
`max_connections`, `max_queued_requests`, `staging_chunks`,
`slow_request_threshold_ms`, `reactor_stall_threshold_ms`; all documented
in `docs/configuration.md` and `macha.yaml.example`. Not in this release,
deliberately: `sendfile`, a second reactor, HTTP/2, in-process TLS, and the
RPC transport, which is also thread-per-connection and could take the same
design later.

## 0.42.1: The health route says what it is (development)

**`GET /api/v1/health` now identifies the server.** The body gains a
`service` field, the literal string `macha`, and a `version`, alongside the
existing `status`:

```json
{"service":"macha","status":"ok","version":"0.42.1"}
```

Until now the whole body was `{"status":"ok"}`, which says nothing about what
answered. That is fine for a liveness probe and useless for identification,
and identification is what a client needs when a person types an address into
an endpoint box, or when a web build probes its own origin for an API. The
case that prompted this: macha-client's own deployment requires the web host
to serve `index.html` for unknown application paths, so a host serving the
client but *not* running Macha answers this route with `200 text/html` - and
core's `checkEndpointConfiguration`, which confirms an endpoint on
`response.ok` alone, would adopt it and then fail every call against a pile of
HTML. Core already ships an `unconfirmed` result meaning "reached, but it did
not identify itself as a Macha server"; there was no way to be sure of that
distinction, so the field existed and the check behind it did not.

`service` is present in every state, both `503`s included. That is deliberate
and is the half a caller is most likely to skip: identity and readiness are
different axes, so a node reporting `starting` is one to wait for rather than
one to fall back from, and the body that says so is the one nobody parses.

**`version` is here by an explicit operator decision, over the argument for
leaving it out.** `test_users` has pinned since 0.38.5 that this route names
no build, on the grounds that it needs no token and so tells an
unauthenticated caller which known defects apply. The decision taken, and the
reason, are recorded at `health_response()` and in that test rather than left
to be rediscovered: `service` already names the product, and anyone reading
that will try the known Macha exploits regardless - the version narrows which
one they reach for, not whether they try. What it genuinely buys an attacker
is a way to index *unpatched* hosts at scale, which is a mass-scanner's
economics and not this project's threat model.

What stays out is the cluster's shape: no node id, no topology, no
capacities. That is what `view_status` is for. A client must gate on `service`
alone - asserting on `version` would break it every release - and the client
team has confirmed it does.

Nothing else about the route changed: still no session and no role (it is the
first bearer-auth exemption, checked ahead of the readiness gate), still the
same three states with `200` for `ok` and `503` for `starting` and `failed`,
still the cluster-wide CORS headers with `Access-Control-Allow-Origin: *`, and
still no `Cache-Control` - clients should keep sending `no-store`.

Mixed fleets need no flag day. The route itself dates from 0.38.5 (before that
a node answers `401`, because auth runs ahead of routing, which is not
identification and simply will not be adopted), and the client rule is "if
`service` is present it must be `macha`", so a cluster upgrades node by node.

Tested end to end against a real `Service` over HTTP with no bearer token, in
both the starting and the serving state, using the existing control-plane
startup gate to catch the `503` - the state that is otherwise never exercised.

## 0.42.0: Nodes that cannot be connected to (development)

**A node behind CGNAT is a full participant, and an edge node can store
nothing.** Two node properties, `network.inbound_capable` and
`storage.hosts_extents`, each `true | false | auto` (default `auto`),
self-declared and gossiped in every node's record (protocol 21, a
rolling-upgrade event: mixed clusters refuse each other's handshakes as they
always have). Plan and the verified state of the transport it builds on:
`TODO/archive/2026-09-15-inbound-incapable-nodes-plan.md`.

The transport already worked in both directions over one session: when a
node dialled a peer, the peer registered that session as an inbound route
and used it for everything, and liveness and the GC fence were satisfied by
the dialling side alone. What did not exist was any way to *not* dial a peer
that cannot be dialled, or to ask it for a lane. Now: a peer whose gossiped
`inbound_capable` is false is never dialled. `RpcClient::connection()` sends
a `dial_request{lane}` over the CONTROL session that peer opened and waits
(bounded by `connect_timeout`) for the reverse dial to arrive; with no such
session the call fails at once with the same transient error a refused dial
would have. An inbound-incapable node keeps CONTROL and DATA dialled to every
capable peer on its own account (it is the only side that can restore its
reachability), so the request path only covers the window after a drop. The
membership loop stops trying to exchange with such peers when no session
exists -- the `bootstrap: connect: Connection refused` line every heartbeat
is gone for them -- and `all_known_reachable()` no longer fences on a pair
that both accept no inbound connections, since they can never authenticate
each other directly and it is not a fault.

Two transport changes benefit every NAT'd node today. Every socket now sets
kernel keepalive at 60 s / 15 s / 4 (the OS default first probe is two hours
out, longer than any NAT keeps an idle mapping), and the health probe covers
the DATA lane as well as CONTROL, so an idle DATA session that died under an
expired mapping is closed and, on the incapable side, redialled before a
viewer's next read pays a stall.

`hosts_extents: false` is the edge node: it serves the API and media to its
own network from its block cache, publishes writes to the owners over its
own DATA sessions, and stores no extents, so `storage.data` may be omitted
entirely -- it runs an *empty* `StoragePool` (`capacity=0`, every call
answers "not present"/"no space") rather than making the store optional at
forty call sites. Placement has one choke point, `DistributedStore::ranked()`,
and it now filters the active set to hosting nodes; that single change
covers owners, `should_own`, retention candidates, repair, prompt
replication and rebalance. Universal objects are pushed to hosting nodes
only. A node that stops hosting drains through the ordinary repair push. The
capacity aggregates, `logical_capacity` and Status count hosting nodes only.

`inbound_capable: auto` resolves from evidence: once a CONTROL session to a
capable peer exists, the node sends a `dial_back_probe` naming its advertised
endpoint and the peer makes one throwaway TCP connection to it -- a distinct
`probe` transport lane that handshakes (authenticating both ends) and closes,
registering no route, so a probe can never retire a real session in
`reconcile_locked()`. Two consecutive failures resolve `false`, one success
resolves `true`; the answer is persisted under `state_path/connectivity/` so
a restart is not a placement event, re-checked every 10 minutes while false
and every hour while true, logged at INFO on change naming the deciding
peer, and rate limited per asker on the answering side. `hosts_extents: auto`
follows: false with no backends or when inbound resolves false.

Refused at start-up rather than half-working: a founding node with
`inbound_capable: false`, or a joining node whose every bootstrap peer is
known to be incapable. Status: `nodes[]` gains `inbound_capable`,
`hosts_extents`, `dialable` and, on the local node, the configured modes;
`connectivity` gains the resolution and its dial-back evidence;
`cluster.conditions` gains "N node(s) accept no inbound connections", "no
inbound-capable node hosts extents" (critical) and "replication N requires N
extent-hosting nodes; M known". The known-node roster is v3 (flags per
entry; v1/v2 read back as capable hosting nodes).

One incidental fix the flags exposed: `Membership::observe()` replaced a
peer's record with the handshake-time copy on every direct observation, so
the heartbeat ping rewound whatever fresher gossip had merged (capacity,
generation -- and now flags, which would have flapped placement every
round). The newer record wins; a direct observation only refreshes liveness.

Tests: a black-hole-advertised node (192.0.2.1, TEST-NET-1) with a short
connect timeout stands in for one behind CGNAT, no OS firewall needed. The
transport case proves control flows both ways over the one session, a
`get_object` from the hub triggers a dial request and completes, a dropped
DATA lane is redialled without a request, the hub never creates a
connection, and the probe distinguishes a dialable peer from one that is
not. The runtime case proves `auto` resolves false after two failed
dial-backs with `hosts_extents` following, survives a restart as
`persisted`, flips back once the address is dialable, and that a founding
incapable node is refused. The storage cases prove an edge node joins, is
never an owner for any key on any observer, writes to owners and reads back
through its cache; and that a node flipping hosting→non-hosting drains
through repair. Codec, roster, GC-fence and configuration rules are covered
in foundations; YAML parsing of both keys and a data-less storage section in
runtime_dependencies. Still open from the plan: whether a draining node's
*retention claims* release without special treatment (the drain test uses
unretained objects; the publication path is the next thing to exercise), and
the cluster UAT on node-f.

## 0.41.1: The writer's garbage collector wakes up (development)

**Superseded catalogue artwork is now reclaimed on the node that wrote it.**
0.41.0 shipped this as a P0 storage leak with the evidence but not the cause:
after a burst of artwork replacements the writing node kept all four
superseded objects indefinitely while its peer reclaimed them, both
catalogues converged and agreeing. The backlog named two candidate
mechanisms, and a `MACHA_TEST_LOG_LEVEL=DEBUG` repeat run reading the
writer's maintenance decisions ruled out both: the retention claims were
already dominated by the release clock (claim dots 4/6/9/11 against a clock
of 13, no release ever applied), and the sweep window was not being pushed
forward by the writer's own events. The writer's maintenance loop was
*asleep* -- one pass in 27 s, stage `wait`, next deadline 30 days out.

The mechanism: a pass that starts `busy` (foreground or interactive I/O
inside `maintenance.foreground_quiet`) suppresses GC, repair and rebalance,
and is supposed to hand the decision back once the foreground goes quiet.
It armed that wake-up only while the foreground was *still* inside its quiet
period at the end of the pass. A pass that started busy and ended after the
quiet period had elapsed -- with the GC window already expired too, so the
GC deadline did not apply either -- armed nothing and slept until the next
unrelated event. On the test cluster that was the scrub deadline; on a real
node it is whenever metadata next changes, which on a quiet library can be
hours, and the dead bytes sit there until then. `Service::loop` now always
bounds a busy pass's sleep by the remaining quiet period, zero included.
Measured before: 1-2 misses in 60 reps of the coalesced-burst case at DEBUG,
`busy=1 gc_quiet_ms=-2 wait_ms=2591999883`; after: 300/300 reps at DEBUG, then three
full-suite runs, 441/441 each.

The diagnostics that made this answerable stay in: the loop logs at DEBUG
why the destructive sweep did not run (only when the answer changes) and
what a sweep did; `Service::maintenance_stage()` and
`maintenance_sleep_diagnostic()` say where the loop is and what it decided
before sleeping; `RetentionStore::claims()` exposes an object's claim dots; a
publication attempt that fails after placing its claims logs its sequence;
and the coalesced-burst test prints all of it on a miss instead of "GC did
not finish in 12 s".

**`FuseFrontend::wait_for_idle` no longer reports idle with work
outstanding.** `status()` sampled the data queue, the deferred inodes and
`active_data` at three different times, while a publication cycles
deferred → queued → active → deferred under `data_queue_mutex`. An inode
could leave the place already counted and enter one not yet counted, so the
composite read idle from a mount about to re-admit work; there was also an
uncounted window between an enqueue being decided (`data_enqueue_pending`)
and the queue push. Every count is now taken under `data_queue_mutex` in one
sample (the inode list copied out first, `admit_deferred()`'s pattern, so the
queue mutex is never held under `namespace_mutex`), and a decided enqueue
counts as pending. Seen as
`filesystem_fuse/test_fuse_publication_quanta_are_fair_and_byte_bounded`
failing three assertions at once after `wait_for_idle(30s)` returned true
(1 in 2,646 case-runs). Test-only API today, but the quiescence primitive
most of the FUSE suite waits on.

## 0.41.0: FUSE cannot take the node down any more (development)

**The mount is a supervised subsystem, and a failure in it is now a failure of
the mount.** `FuseFrontend`'s constructor replays the durable operation
journal. When that threw, it threw into `main()`'s outermost `catch`, which
logged and exited the process - metadata, RPC, the HTTP API and playback
included, none of which had anything to do with the mount. That is not a
hypothetical: a 0.24.3 bug in `skip_blocked_namespace_operation()`'s journal
bookkeeping crash-looped `node-e` 49 times before anyone could read why.
0.25.0 built the machinery to contain exactly this (`SubsystemSupervisor`,
`run_supervised`, the plugin ABI) and 0.28.0 proved it on BitTorrent, but the
subsystem that caused the incident was still wired the old way. It no longer
is.

A frontend that cannot be built now faults its own subsystem: logged with the
reason, retried with backoff, and after too many failures in the window marked
`disabled` for an operator, while the node carries on serving everything else.
`GET /api/v1/status` reports it in the `subsystems` block it has carried since
0.25.0, which until now was always empty for FUSE.

**A mount that disappears is remounted, not escalated to a process exit.** The
mount-table watchdog has detected external unmounts since 0.23.0, and what it
did about it was call for service shutdown and return exit code 8 for systemd
to restart the whole node. It now reports a subsystem fault, and the supervisor
rebuilds the mount in place: `restart_count` climbs, `last_fault` names the
cause, and nothing else on the node is interrupted. A mount that keeps dying
walks into `disabled` rather than remounting forever - `RetryState::succeeded()`
deliberately keeps its failure window, so a clean start between faults resets
the backoff without resetting the budget. The covered mountpoint stays
non-writable across the whole cycle.

**`SIGHUP` configuration reload works on a mounted node.** `main()` ran the
FUSE event loop on its own thread whenever a mount was configured, so libfuse's
signal handlers - not Macha's - owned `SIGINT`/`SIGTERM`/`SIGHUP`, and reload
was silently unavailable on precisely the nodes that mount. `main()` is now an
unconditional `sigwait` loop in every configuration, the mask installed before
`Service` exists so every thread it starts inherits it, libfuse's own workers
included. FUSE no longer installs signal handlers at all, and the mount's exit
is no longer the process's exit: the exit codes 3–8 that `run_fuse()` returned
are gone.

**The initial-namespace wait is bounded and cancellable.**
`wait_for_initial_namespace()` polled in 100 ms sleeps forever, with no timeout
and no cancellation, from inside the constructor. A node whose metadata replica
never became available hung there indefinitely with one debug line to show for
it, and on a supervised thread it would have held shutdown for just as long. It
now takes the supervisor's stop token and a new
`fuse.initial_namespace_timeout_ms` (default 10 minutes; 0 restores the old
unbounded wait). It bounds "no metadata has arrived at all", not "recovery is
slow" - the 2026-09-06 lesson, where a 120 s elapsed-time gate turned a
progressing five-minute replay into a crash loop, is why nothing else on the
startup path is timed against it.

**`libmacha-fuse.so` is a new file you must deploy.** The libfuse adapter is a
`dlopen`'d plugin now, alongside `libmacha-torrent.so`; a node that receives a
new `macha` and `libmacha_core` without it silently loses the ability to mount,
and one that receives a mismatched plugin refuses to load it on the build
stamp. Copy `bin/macha`, `lib/macha/libmacha_core.*` and `lib/macha/plugins/`
together and verify hashes across all of them. The boundary is libfuse alone:
`FuseFrontend`, the journal and the mountpoint helpers are core's own code and
stay in `libmacha_core`, so the plugin file decides whether this node can
*mount*, not whether it has a filesystem. `fuse_stub.cpp` is deleted - plugin
absence is capability absence, with nothing compiled in to stand for it.

**`RpcServer::stop` no longer runs queued requests during shutdown.** The
worker loops only return once their queue is empty and queued requests were
dropped only *after* the join, so every request that arrived just before
stop() was executed against a node whose outbound transport, retained-memory
ledger and local writer had already been stopped -- and one that blocked
there blocked shutdown for good. Two 120 s test timeouts on 2026-09-14 ended
at `shutdown: RPC sessions reaped` for exactly this reason. Queued requests
are now dropped with an error reply before the workers are joined, and the
join is logged (`RPC workers joining/joined`). The blocking handler itself
was not captured; if a shutdown hangs again, that log line is where to look.

**The test runner can measure a flake instead of remembering it.**
`--repeat N` runs every selected case N times across the parallel slots and
prints a per-case failure count; `MACHA_TEST_LOG_LEVEL=DEBUG` captures the
product's DEBUG log per case, shown only when the case fails. Two things the
suite did to itself are fixed: concurrent runners shared the same port
blocks and, since every test cluster shares one key, merged each other's
clusters (a per-run `MACHA_TEST_PORT_SALT` now separates them); and
`TempDir` kept whatever a pid-reused, runner-killed predecessor left behind,
so a fresh node could "recover" another test's state. Six cases that failed
under load were classified and fixed; the list and the numbers are in
`TODO/archive/2026-09-14-test-suite-must-be-deterministic-plan.md`.

The case that had been waved past most often --
`hydration_catalogue/test_catalogue_uses_final_state_after_coalesced_metadata_burst`,
"at least five separate occasions" per the backlog -- turned out to be four
distinct defects in one test: an exact repair count the product never
promised, an assertion that gating metadata *repair* also freezes the
committed generation (it does not; replication pushes accepted commits), a
baseline sampled after its own quiescence wait rather than being the snapshot
that satisfied it, and a capture that could latch onto a repair from before
the burst it was measuring. Each was found by instrumenting the assertion
that fired and reading the captured numbers, not by re-running until green;
the numbers are in the plan. 600+ reps clean afterwards.

Its remaining GC assertion is now self-classifying: on a miss it retries for
a bounded 30 s and reports whether the objects were *ever* reclaimed, which
ones remain and on which node. That already paid for itself -- the two misses
seen (~2 in 300 reps) are not a slow sweep but the writing node reclaiming
none of the four superseded artwork objects while its peer reclaimed all of
them, both catalogues converged and agreeing. Six occurrences later the answer is
not ambiguous: `reclaimed_eventually=no` after 42 seconds, every time. The
writing node never reclaims them. That is a storage leak on the ordinary
artwork-replacement path, it is **not fixed here**, and it is now a P0 in
`TODO/ACTIVE.md` with the reproduction and the evidence rather than a test
that fails sometimes.

**Also in the supervisor, because FUSE is the first subsystem that needed it:**
`Subsystem::attach_fault_sink()` lets a subsystem report a fault its own
threads discovered after `start()` returned. Phase 1 left that half unbuilt on
purpose ("better designed against a real one than guessed at now"); a lost
kernel mount is that shape. `SubsystemSupervisor::add_builtin()` supervises a
subsystem linked into the binary, and `restarting` is now used where every
attempt after the first previously reported `starting`.

**Two behaviours moved and are worth knowing about.** Mountpoint preparation
(stale-mount recovery plus the fail-closed guard) still runs in `main()` before
any service starts, so the pre-mount window stays shut, and *also* runs before
each mount attempt, which is what a remount after an unexpected loss needs. And
the fail-closed guard now restores the mode the covered directory had before
anything guarded it, recorded once per process: a second mount attempt finds
the directory deliberately non-writable, and recording *that* as the original
would have made a later clean unmount fail it closed permanently.

Gated by `fuse_subsystem/*` - construction fault, mount loss and rebuild, clean
stop, declining without a mount path or a driver, and the real `dlopen` path -
plus `subsystem_supervisor/*` for post-start faults, builtins, and stopping
while a factory is still blocked. libfuse sits behind a `FuseMountDriver`
interface so all of that runs without a kernel mount, which is why the mount
lifecycle has test coverage at all. `foundations/test_main_owns_signals_and_never_runs_the_mount_itself`
keeps `main()` from growing the branch back. Full suite: 441 passing.

Phase 2 of `TODO/archive/2026-09-05-subsystem-plugin-isolation-plan.md`, planned in
detail in `TODO/archive/2026-09-14-fuse-supervised-subsystem-plan.md`. That plan's
Stage A and Stage B both landed here. Its Phase 3 audit item was struck as
already satisfied by Phase 0.

## 0.40.1: Repair says what it cannot reach (development)

**An object no node can supply is now counted and named, instead of passed
over in silence.** `DistributedStore::repair_step()` contained no `Log::` call
of any kind. Its pull side asks for each object this node should own and does
not have; when no peer answers with the bytes, it moved on without a word, on
every pass, forever. That is precisely the shape of an unavailable extent -
the live namespace still references it and nothing in the cluster holds it -
and it is the question an operator actually has after a node leaves, which
until now could not be answered from the running system at all: Status carries
`convergence`, `data_store`, `retained_memory` and the rest, and nothing about
object availability.

`diagnostics.repair` now reports `unsourceable_objects`, a cumulative count,
alongside `unsourceable_sample`, up to 32 distinct object ids, and
`local_unreadable_objects` - the other silent case, where this node's own store
listed an object in its cursor and then could not read it back, which is what a
failing disk looks like from up here. A warning names the object and the running
total, rate-limited to one line a minute per kind: a cluster that has genuinely
lost a node can be missing a great many objects at once, and a line per object
would bury the journal at the exact moment someone needs to read it.

**It counts rather than concludes, and says so.** A pull can also miss because
a peer was busy, an RPC failed, or a budget ran out, and the next pass will try
again. A small figure that stops growing is ordinary; a total climbing across
passes, or the same ids recurring in the sample, is the signal. That distinction
is in the code comment and in the Status block, so nobody reads a 3 as data loss.

Costs nothing: both counters increment inside a loop that already exists and is
already bounded by scan, operation and byte budgets plus a yield check, on a
path that has just completed a failed remote fetch. The sample is a deque capped
at 32 behind a leaf mutex that holds nothing else, and the log call happens
outside it. Nothing new walks the namespace or the store.

Gated by `test_repair_counts_an_object_no_peer_can_supply`, which also pins that
an object that *is* present is never reported as unsourceable - a counter that
cries wolf is worse than none - and that repeated passes over the same
unobtainable object do not grow the sample. Neutering the call fails it at the
wait.

## 0.40.0: Five operator decisions, and artwork that can finally be cached

Five operator decisions taken on 2026-09-13, each of which had been sitting in
`TODO/ACTIVE.md` as a question rather than as work.

**Artwork URLs are stable, so artwork can finally be cached.** The expiry in a
signed artwork capability URL is now quantized to a bucket of the configured
TTL instead of being minted from the instant of signing. A browser keys its
cache on the full URL including the query, so a fresh `exp` meant a fresh cache
key: every catalogue read produced a different URL for the same poster, at
millisecond granularity, for every item - twice per item, since `artwork` and
`effective_artwork` are both emitted - and the `public, max-age=86400,
immutable` header the artwork response has always sent was therefore never once
consulted. Posters were re-fetched over the network on every page load, and two
client teams independently built the same id-to-URL memo to work around it. The
expiry now rounds up to the bucket *after* next rather than to the next one, so
the URL is byte-identical for every request inside a bucket while its remaining
validity is always at least the configured TTL and at most twice it - a naive
boundary would have given a URL minted just before one a lifetime of almost
nothing, invisibly to the client holding it. Gated by
`test_catalogue_artwork_url_is_stable_so_it_can_be_cached`, which also pins that
the list and item routes, which sign separately, agree.
A separate observation for whoever picks up the remaining complaint: because
there was no bucket at all before this, "cached posters go stale after a minute
or two" cannot have been a bucket expiring, and still has an unmeasured cause.

**An abandoned playback session no longer holds a transcode slot for half an
hour.** The video/audio transcode entitlement lives on the session, not on the
pipeline, so reclaiming an idle engine at `pipeline_idle` only made an
abandoned session cheap - it went on holding the slot until the session itself
expired at `session_idle`, 30 minutes, and with `max_video_transcodes: 1` that
closed the node to transcoding for the whole of it while the node looked
perfectly healthy. No client-side fix reaches this: a suspended app's closing
`DELETE` may never leave, and a client that crashes, is force-quit or loses
power can never send one. A session that has **never** served a stream object
now expires on `streaming.session_unused_idle_ms` (default 120 s) instead.
Deliberately "never", not "not recently": one playlist, fragment, subtitle or
Direct Play body is enough to earn the full `session_idle` permanently, so a
paused or seeking player is never evicted by this clock, and both clocks run
from the session's last interaction of any kind, so a client that is still
polling or PATCHing is never evicted either. `stream_touched` could not answer
the question on its own - it is set at construction and reset by every
`start_pipeline()`, so it says "not recently" and never "not ever". The reaper
takes the lesser of the two budgets, so an unused session can never outlive a
used one whatever the configuration says. `playback/status` reports
`session_unused_idle_ms` and `unused_sessions_reclaimed`. Gated by
`test_a_session_never_streamed_from_does_not_hold_a_transcode_slot`.

**`GET /api/v1/users` answers under `items`, like every other collection in the
API.** It answered under `users` until now, inherited from the manage endpoints
rather than chosen, and each client had to learn that separately. Single
records from `POST`/`PATCH` are unchanged and still bare. `@machafoundation/core`
has accepted either key since its 0.8.0, so no client needs a release; node-d
continues to emit `users` until it can be upgraded, which the same code covers.
The envelope is now pinned by a test.

**FUSE traffic is loader traffic, and the code no longer pretends otherwise.**
`FuseFrontend::note_viewer_activity()` was declared, documented as "called by
the kernel adapter before viewer-critical open/read callbacks", defined - and
called by nothing but tests. Reads through the mount open with
`FrameType::loader` unconditionally, and the operator confirmed that is correct:
a mount is a convenience and an import path, not a viewer, and the viewer
priority it would claim belongs to real playback. The hook is gone, the policy
is written down where the class is declared, and the tests that used it to
simulate viewer pressure now drive `FileSystem::note_foreground_activity()`
directly, which is what the HTTP playback path actually does.

**`MANIFEST.sha256` is deleted.** 104 of its hashes no longer matched, nothing
in the build referenced it, and its only remaining function was to misinform
anyone who ran `shasum -c` against it.

The version was opened because 0.39.1 removed a field from a
response that clients poll - `diagnostics` is no longer on `/api/v1/status` -
and that is a breaking, client-visible change which a patch number understated.
Pre-1.0, it earns the minor. The next piece of work starts from this number.

**The cluster runs 0.39.1, and that is correct rather than drift.** No code
sits between the two versions. Redeploying purely so the nodes report the new
string is cosmetic, and a rolling restart costs a viewer interruption, so it
was deliberately not done.

Where the 0.39 line ended up, deployed to node-c and node-e and verified live:

- `/api/v1/health` - unauthenticated liveness, and the contract every client
  now probes.
- `/api/v1/status` - `view_status`, and lightweight: no diagnostics tree.
- `/api/v1/status/diagnostics` - the same tree as before, on its own route.
- `anonymous` - no password, cannot be given one, and a roles-less anonymous
  account mints a session that grants nothing rather than being reported as
  anonymous access switched off.
- A torn pack tail truncates instead of taking an 8 TB backend offline.

node-d has none of it. It is four releases behind, its sshd offers password
authentication only, and it needs console access.

## 0.39.1: Polling Status no longer pays for diagnostics (development)

`/api/v1/status` computed and returned the whole `diagnostics` tree on every
call. Clients poll that route. Measured against the live cluster, diagnostics
was **10,091 of 14,914 bytes - 68% of the payload** - but the bytes are the
small half of the problem. Reaching those numbers means touching most of the
node's subsystems: the RPC client and the RPC server, the storage pool, the
retained-memory ledger, the data-resource arbiter, the metadata replica, the
FUSE frontend, the user table. Each has its own lock, and several of those
locks are held by precisely the busy paths that make someone reach for Status
in the first place. A poll had no business taking any of them.

- **`GET /api/v1/status` is now the lightweight view**: `cluster`, `nodes`,
  `startup`, `connectivity`, `subsystems`. Membership, telemetry and readiness
  the node already holds decoded - a handful of short mutexes, no I/O, no
  network, and not one diagnostics lock.
- **`GET /api/v1/status/diagnostics` is the expensive half**, unchanged in
  content and shape (`{"diagnostics": {...}, "generated_at_unix_ms": ...}`).
  Same `view_status` role as the rest of the status tree.
- The lightweight response carries **`diagnostics_endpoint`** naming that
  route. A client that was reading `diagnostics` from `/api/v1/status` would
  otherwise get `undefined` and no explanation - the silent-nothing failure
  this project has been bitten by before - so the pointer travels with the
  payload rather than living only in this file.

This is also an experiment with a result either way. If Status is still
occasionally slow now that a poll touches none of those locks, the cause is
not inside the handler, and the next place to look is the HTTP worker pool:
16 workers, a 15 s keep-alive idle timeout, and a backlog check that only runs
*between* requests rather than while a worker is blocked waiting for the next
one on an idle connection.

- Tests: `test_status_is_light_and_diagnostics_have_their_own_route` asserts
  the split by what the polled route *touches* rather than by how big it is -
  no diagnostics-owned field is reachable through it - and that the new route
  is not swallowed by the `/api/v1/status/nodes/` prefix beside it. Four
  existing tests moved their diagnostics assertions to the new route via a
  shared `status_diagnostics_response()` helper.

## 0.39.0: A line under the 0.38 series (development)

No code change. 0.38.3–0.38.5 were written, deployed and verified against the
live cluster in one sitting, and they are coherent enough to name as a series:
**a node no longer loses a disk, an account, or its own diagnostic screen to a
question nobody had thought to ask it.**

- **0.38.3** - one torn 125-byte pack tail no longer takes an 8 TB backend
  offline. Found live: node-c had been advertising 0 G while holding 685 GiB.
- **0.38.4** - `anonymous` has no password and cannot be given one, closing a
  path by which any unauthenticated visitor could mint themselves a credentialed
  session that outlived `allow_anonymous: false`. An anonymous account with no
  roles now mints a session that grants nothing, instead of being reported as
  anonymous access being switched off.
- **0.38.5** - cluster health became a capability (`view_status`) rather than an
  ungated route, and liveness got a route of its own (`/api/v1/health`).

Deployed to node-c and node-e. **node-d is stranded on 0.38.1** - its sshd offers
password authentication only and needs console access - so it carries none of
the above and is the one node where `/api/v1/status` is ungated, `anonymous`
can still be given a password, and `/api/v1/health` 404s.

What this line is drawn *for*: the next piece of work is splitting the
lightweight status view from the expensive diagnostics tree, which changes the
shape of a response every client polls, and that is better started from a named
boundary than from the middle of a run.

## 0.38.5: Cluster health is a capability, and liveness is its own route (development)

`/api/v1/status` carried no role. The argument for that was sound as far as it
went - an importer watching an ingest is the person who most needs to know
whether the cluster is healthy, and gating the diagnostic screen behind
`manager` takes it away at exactly the moment it earns its place. What it could
not express is the other case: a session the cluster granted *nothing* - a
roles-less `anonymous` session, which 0.38.4 made a legitimate and useful state
- was still shown the node roster, every node's capacity and usage, the
metadata generation, subsystem states and the whole diagnostics tree.

**New role `view_status`**, and the status routes now require it. The old
argument is kept as an implication rather than as an absent gate: every
capability implies `view_status`, exactly as every capability already implied
`media_viewer`, so no account that could see health before loses it. It is the
weakest capability - implied by everything, implying nothing - so granting it
alone is how an operator makes cluster health public without handing out media.
An account granted nothing has it too: nothing.

- `GET /api/v1/status` and `/api/v1/status/*` require `view_status`.
  `POST .../connectivity/check` requires `manager`: it is not a read, it makes
  this node dial every peer on the caller's say-so.
- **Implications are now resolved at mint, not only at write.** `verify()` and
  the anonymous mint path run `expand_roles()` over the stored set, so an
  account written before `view_status` existed gets it on its next login with
  no migration and no rewrite of the user table. Without this, upgrading would
  have taken Status away from every existing account until each was edited by
  hand.
- Genesis `root` gains it (`all_roles()`), and it is grantable through the
  users API like any other role.

**New route `GET /api/v1/health`**, unauthenticated and role-free, for the
things that were reaching for `/api/v1/status` to answer a question it was
never the right route for: is this node serving. `200 {"status":"ok"}` when it
is, `503 {"status":"starting"}` or `{"status":"failed"}` when it is not - the
HTTP status carries the same answer as the body, so a probe that parses nothing
still works. It deliberately reports nothing else: it is reachable wherever the
API is reachable, by anyone, so it carries no version, no node identity and no
topology. Anything beyond liveness is a question about the cluster and needs
the capability that says so.

One ordering bug fixed in passing: `handle_http` dispatched Status *before* the
role gate ran, so a `required_role()` entry for it would have been unreachable
had one existed. Status now dispatches after the gate, and still ahead of the
services-ready check - a node that is still recovering is exactly when it is
asked what is wrong.

- Tests: `test_status_needs_view_status_and_health_needs_nothing` (roles-less
  session refused with the role named, `view_status` alone admitted to status
  and refused media, an importer still admitted, and health answered with no
  token and nothing in it), `test_role_implications_reach_accounts_written_before_them`
  (a record rewritten the way a pre-0.38.5 node stored it still gains the role
  at mint, with no other widening), and the role-implication cases in
  `test_roles_are_capabilities_not_a_ladder`.
- **Clients must stop using `/api/v1/status` as a health check.** It now needs
  a session *and* a role; `/api/v1/health` needs neither.

## 0.38.4: Anonymous has no password, and no roles is not the same as disabled (development)

Two things about the `anonymous` account were wrong, and they were the same
mistake seen from different sides: treating it as an ordinary account that
happens to be reached unusually, rather than as the one account that is only
ever reached without credentials.

**Anonymous can no longer be logged into, and has no password to log in with.**
`session.allow_anonymous: false` guards the no-credentials mint path only. The
username/password path never consulted it, so anyone who knew the anonymous
account's password could `POST /api/v1/session` as `anonymous` and receive a
session carrying its roles **with anonymous access switched off** - and that
session was an ordinary bound one, so it outlived the switch.

Nobody knew that password, because genesis generated a random one and told no
one. But the API invited an admin to set one (`set_password` was advertised
true for anonymous, with a comment calling it harmless), and worse:
`/api/v1/users/me` requires only `media_viewer`, which anonymous holds at
genesis, and a self `PATCH` carrying a password set the credential and handed
back a fresh token. **Any unauthenticated visitor could give the anonymous
account a password of their choosing and then log in as it.** That is the hole;
the pointless random password was the thing that made it look harmless.

So anonymous now has no credential at all - `kdf` 0, no salt, no hash, via the
new `UserStore::create_without_password` - and:

- `UserStore::verify` refuses the `anonymous` username outright, through the
  same dummy-KDF path as an unknown user so the refusal is not distinguishable
  by timing. This is what makes the credential a cluster created before 0.38.4
  already carries inert, with no migration and no write: the record can keep
  its old hash, and nothing will ever reach it.
- `UserStore::update` refuses a password change on anonymous, so the API, the
  CLI and any future caller are all covered by one rule in one place - the
  same discipline as the last-user-manager check beside it.
- `UsersApi` returns `409 no_password` and reports `mutable.set_password:
  false`, so a client does not draw a field the server will refuse.
- `macha-users passwd anonymous` refuses with the reason rather than a bare
  failure from two layers down.

Roles stay entirely ordinary on anonymous: they are the only control over what
an unauthenticated visitor may do.

**An anonymous account with no roles now mints a session that grants nothing.**
It previously reported `403 anonymous_disabled` - the same answer as anonymous
access being switched off. Those are different states and a cluster may
legitimately be in either: "visitors may connect but may do nothing" is how a
registered-users-only deployment is expressed, and the client needs the empty
role list to know to put a login in front of the viewer. Conflating them told
the client "log in" when the truthful answer was "you are in, and this cluster
grants visitors nothing" - and since the client had no session at all, every
subsequent request 401'd and the symptom read as an unreachable cluster.
`disabled` now means `allow_anonymous: false`, or no anonymous account on this
node, and nothing else. Found by the web client session against node-c after
the operator removed `media_viewer` from anonymous.

- Tests: `test_anonymous_has_no_password_and_cannot_be_given_one` (every
  password refused including the empty one, the store refusing an update, the
  `/users/me` escalation refused, the mutability flag), and
  `test_anonymous_with_no_roles_still_mints_a_powerless_session` (roles-less
  mint succeeds with `roles: []`, and only `allow_anonymous: false` yields
  `disabled`).
- Also removes a dead sealing helper in `tools/users_admin.cpp` that every
  mutation has routed through `UserStore` since 0.38.0.

## 0.38.3: A bad pack record no longer takes the backend offline (development)

node-c ran for a day advertising 0 G of storage. Its 8 TB DATA backend had
gone offline at start-up over one record in one 29 MB pack:

```
WARN storage backend offline /mnt/diskB: corrupt pack header at
     .../pack-00000000000000001206.pack offset=29841717
INFO node data storage ready used=0 capacity=0
```

Exactly 125 bytes - one pack header's length - followed the last good record,
and they did not decode. That is what a power loss leaves when it lands
between the pack `write()` and the durability domain's `syncfs`: ext4 commits
the file's new length while the block that was to hold the header is
zero-filled or partial. Nothing past that point was ever acknowledged, so the
tail holds no data the cluster was told it had. Recovery handled two torn-tail
shapes - fewer bytes than a header, and a header whose payload runs past the
end - and truncated both; a header that was *present but undecodable* threw
instead, the `LocalStore` constructor failed, and the pool marked the backend
offline. The node then reported data storage *ready* with `capacity=0`, and
the node loop's periodic re-probe re-ran the same recovery into the same throw
every heartbeat, logging nothing after the first time. With node-e also down,
replication 2 had one eligible target, which is why a client saw 42% of
artwork on both reachable nodes or neither.

Recovery now settles an undecodable header by looking for a decodable one
after it (magic match, then the header's own SHA-256), reading the rest of
that one pack in bounded chunks:

- **Nothing decodable follows:** a torn tail. Truncated and logged like the
  other two shapes (`truncated undecodable pack tail … zero_header=0|1`).
- **A decodable record follows:** damage inside the pack - bit rot, an
  external edit. Truncating would discard the live records behind it and
  refusing the pack would take the whole backend offline over one record.
  The unreadable span is skipped and counted as dead bytes for compaction,
  the records after it are indexed normally, and the loss is logged at
  `error` (`skipped unreadable pack region … bytes=N`). Objects recorded in
  the span are absent from this backend and are repaired from replicas; a
  tombstone lost there can resurrect an earlier record of the same object
  until GC reaches it.

Neither shape takes the backend offline any more. A real I/O error while
reading a pack still does, and the existing re-probe brings the backend back
once the disk answers again.

- Status: `diagnostics.data_store.{pack_recovery_truncated_tails,
  pack_recovery_skipped_regions, pack_recovery_skipped_bytes}`, summed across
  online backends; non-zero skipped figures mean this node lost objects it
  once held.
- Tests: `test_pack_recovery_truncates_undecodable_header_at_tail` (a
  zero-filled header, a garbage header, and a garbage header with a partial
  payload - all truncate to the intact boundary and the pack stays writable),
  `test_pack_recovery_skips_unreadable_region_before_live_records` (a flipped
  checksum byte in the middle record: nothing truncated, neighbours live, the
  lost object re-storable, compaction reclaims the span).
- Nothing was done to node-c's pack by hand. Deploying this release and
  restarting the node is the repair: recovery truncates the tail itself.

## 0.38.2: libtorrent's port mapping is stated, not assumed (development)

libtorrent maps its own listen port with UPnP and NAT-PMP, and both default to
on inside libtorrent. Macha set `enable_dht` and `enable_lsd` from
configuration but never touched these, so the session created router mappings
regardless of what the rest of the configuration said: a node with
`network.upnp.enabled: false` still had libtorrent mapping 6881, which no
setting mentioned and nothing could refuse.

New `torrent.upnp` and `torrent.natpmp`, both defaulting to true - which is
what libtorrent was doing anyway, so no node changes behaviour. The point is
that it is now refusable, and visible to anyone reading the configuration.

They are deliberately separate from `network.upnp`, which maps the cluster RPC
port through Macha's own miniupnpc client. The two map different ports for
different reasons and an operator may reasonably want one without the other;
inheriting would have silently changed what a node does on upgrade.

Found while diagnosing torrents that loaded and then froze. The freeze itself
was `torrent_listen_interfaces()` handing libtorrent the node's advertised
address after that address became a public DNS name: `listen_interfaces` takes
an IP or a device, never a hostname, so the session bound nothing at all and
sat in `dl metadata` for ever with no error - the same silence 0.37.2 was
written to remove, from a new cause. Two nodes were unwedged by setting
`torrent.listen_interfaces` explicitly; the derivation itself is not yet
fixed.

## 0.38.1: Version bump (development)

No functional change since 0.38.0. The version is incremented so the build
running on the cluster is distinguishable from the one 0.38.0 first described,
which matters while nodes are being rolled forward at different times.

## 0.38.0: Cluster users, passwords and roles; login works on a node that is alone (development)

Macha had sessions but no people. Every session carried a `roles` list and a
`session_has_role()` helper that nothing called, so one bearer token granted
catalogue reads, media deletion, namespace deletion and cluster
identity-association reset alike, and `manage_api.cpp` advertised
`"privileged": false` while gating deletion behind the same token as reads.
This release adds the accounts, and gates the routes on what those accounts
may do.

The design constraint that shaped everything: **logging in must not depend on
the cluster being healthy.** Users, passwords and roles are cluster-replicated
state, but verifying a password reads only this node's memory and its own
disk -- no RPC, no metadata, no catalogue. A node whose metadata has gone
`read_only`, or which is temporarily alone, still authenticates every account
it knows about. That is deliberate: the subsystem most likely to be sick when
you need to log in must not be in the login path. Putting users in the
metadata layer was considered and rejected for exactly this reason.

**Two accounts exist from the moment a cluster is founded.** The node with no
bootstrap peers -- the same test `MetadataReplica` already uses to decide
whether its genesis record is authority -- creates `root` (every role) and
`anonymous` (`media_viewer`) on first start and never again. root's generated
password is written to `<state_path>/genesis-root-password`, mode 0600, and the
log says where it is rather than what it is: a log line is shipped, rotated and
read by more people than that file is. Neither account can be renamed or
deleted; everything else about them is ordinary. The check is "the table has
never held anything", tombstones included, so deleting root does not cause the
next restart to mint a new one with full privileges.

**No recovery key, and that is a decision.** A key would have to be
presentable without an account to be useful, which means a standing
unauthenticated path to the most privileged account in the cluster, on a
surface that includes an offsite node -- bought with a capability that already
exists behind strictly more access, since the only party who could present one
is the operator, who has root on a node and can run `macha-users passwd root`.
The machinery (an X25519 envelope sealing the cluster key, so a key could be
checked without anything derived from it being stored) is implemented and
tested but unused: the design is sound for a model where the operator cannot
get a shell, and that model does not exist here. `macha-recover` ships, says
so, and points at the command that does work.

**At least one account always holds `manage_users`.** Removing the role from
the last account that has it, or deleting that account, is refused with its own
error code -- root included, whose roles are otherwise ordinary. The rule is
about the role rather than any particular account, so it moves as the role
moves, and it is enforced in `UserStore` rather than only at the API so no
second caller can route around it. A client is told which roles are pinned to
an account rather than being handed a blanket "roles are read-only": the rest
stay editable.

**Anonymous is a real account, not a special case in the auth path.** A session
minted with no credentials is bound to that user and carries its current roles,
so changing what an unauthenticated visitor may do is an ordinary edit of an
ordinary account, effective on the next session rather than on restart. This
matters for televisions, which have no practical way to type a password:
whatever the anonymous account holds is what a TV can reach. `allow_anonymous:
false` turns the mechanism off entirely.

**Roles are capabilities, not a ladder.** Importing does not imply managing,
and managing does not imply handing out accounts. Every role implies
`media_viewer`, and that is the only implication:

    media_viewer  read all media, playback, cluster status
    importer      acquire content (torrents, ingest)
    manager       files, namespaces, catalogue matches, identity-association reset
    manage_users  add, edit and remove accounts

They are resolved once when a session is minted, so a route gate is a single
lookup on the session the caller already presented, checked in one place before
dispatch rather than per handler -- a check a new route can forget to add is
not a gate. `POST /api/v1/session` and `GET /api/v1/session`/`/api/v1/status`
are the exceptions: the first needs no token at all (it is how you get one) and
the last two need a token but no role, so that a client can ask "is my session
live and is this node up" for any account, including one that holds only
`manage_users`.

Three things in the session subsystem turned out to be broken, and all three
are fixed here because this work depends on them:

- **Session gossip had never once run.** `session_sync` was broadcast on
  `FrameType::speculative`, but `class_allowed()` permits a non-control frame
  type only for bulk or priority-data messages and `session_sync` was on
  neither list, so every gossip tick since 0.24.0 threw "message used an
  invalid frame type" into a `catch` that logs at debug. The receiving side was
  equally dead: both inbound readers dispatched only `telemetry` as a
  notification and silently discarded everything else with a zero request id.
  Session replication had been relying entirely on the synchronous push, with
  no working backstop at all.
- **Login blocked on unreachable peers.** `propagate_session` called every peer
  membership still considered active, serially, each to
  `control_no_progress_deadline` (30 s). One peer that was up but not answering
  -- the wireless node, mid-blip -- stalled every login by that long, which is
  precisely the situation in which you need to log in. It is now a best-effort
  notify that queues on open connections and returns; the local merge has
  already happened and the gossip tick is the backstop, so there was never
  anything to wait for.
- **Gossip competed with data work for memory, and could deadlock it.**
  `FrameType::speculative` maps to `MemoryClass::speculative`, the same budget
  loaders and viewers draw from, and both the send (`try_notify`) and the
  receive (`RpcServer::admit_locked`) take a lease from it. Adding session and
  user gossip to the one pre-existing speculative sender (telemetry) was enough
  to starve a node with a tight data budget: on an aarch64 node a loader
  acquire blocked in `DataResourceArbiter::acquire` and never returned. Session
  and user gossip now ride `FrameType::control`, which has its own reserve and
  cannot take memory data work needs. The cost, stated because it is real, is
  that gossip is written ahead of viewer traffic -- acceptable only because
  these payloads are a few hundred bytes and are sent solely when something
  changed. Telemetry deliberately still rides speculative.

  Relatedly, gossip no longer re-announces unchanged state on every tick: every
  inbound notification costs a real RPC admission slot on every peer, so both
  subsystems send when the set changed or a peer appears that has not been
  told -- tracked by peer id, not by count, since a count changes on every
  membership flap -- and otherwise only every 30 s. That interval is the
  guarantee, not a fallback: `broadcast_best_effort()` reports how many frames
  it QUEUED, not how many were delivered and applied, so a peer whose inbound
  route is not usable yet (precisely the state a peer is in while it restarts)
  can be marked told having received nothing. Found during this release's own
  rollout, where an upgraded node came up with an empty user table and refused
  every request until the sending node happened to restart.

**Upgrading an existing cluster: upgrade every node promptly.** A session
minted by a pre-0.38 node carries `roles: ["anonymous"]`, and `anonymous` is no
longer a role -- it is an account. An upgraded node therefore refuses such a
session with 403 on every route. The session wire format is compatible across
the upgrade (a payload of purely anonymous sessions still encodes as
`MACHSES1`), but the role semantics are not, so a client that obtains a session
from an old node and presents it to a new one is refused until the whole
cluster is on 0.38.0. There is no compatibility shim for this today.

Also here: `AuthSession` gains `user_id` and `credential_generation`, so a
password change or a deletion retires every session it minted, on every node,
by replicating one record rather than enumerating sessions. A role change does
the same, because a session carries the roles it was minted with and a demotion
that left them alive would not take effect until they expired. The session wire
format picks itself per payload -- a payload of purely anonymous sessions still
encodes as `MACHSES1`, byte-for-byte what 0.37.x emits -- so a pre-0.38 peer
keeps merging sessions across a rolling upgrade.

Passwords are scrypt (N=2^15, r=8, p=1) with the parameters stored per record,
so they can be raised later without invalidating anyone. The users file is
sealed at rest under an HKDF subkey, because these hashes replicate to every
node including one that is physically offsite. `macha-users` administers the
table offline for bootstrap and recovery; it reads passwords from the terminal,
never from argv.

**A DATA credit wait can no longer hang for ever.** `DataResourceArbiter::acquire`
with no caller deadline waited unconditionally, so a caller holding credit
while acquiring more hung silently and permanently rather than failing. It now
waits in no-progress windows: any release anywhere resets the window, so a
waiter behind genuine work still waits as long as it takes, and only a wholly
stalled arbiter gives up -- logging the class, the byte size, and the used /
active / waiting counts, instead of returning an indistinguishable empty
optional. New `dht.data_credit_no_progress_deadline_ms`, 120 s, 0 restores the
old unbounded wait.

This surfaced because `test_storage_data_credit_reserves_viewer_headroom_and_control`
deadlocked for 360 s on every four-core node while passing on a twelve-core
development machine: `maintenance.background_concurrency` defaults to
`hardware_concurrency() / 2`, and the test's three loader acquires cannot all
be admitted below six cores. The test now states the ceiling it means to test
rather than inheriting one from the host -- a test that depends on the machine
it runs on is not a test.

Unrelated but found while checking a client's assumptions:
`catalogue.api.advertised_endpoint` was accepted without validation, while the
shipped example config has always said a path is "rejected at startup". It now
is, along with a missing scheme, an unbracketed IPv6 literal, and credentials
or a query in the authority. That string is handed to clients verbatim and
every request URL is built from it, so a malformed one used to fail somewhere
far away with no trace of where it came from.

New: `session.allow_anonymous`, `session.max_users`,
`session.max_concurrent_password_checks`, `session.failed_login_attempts`,
`session.failed_login_lockout_ms`. `GET /api/v1/status` reports the user count,
tombstones and a table hash, so cross-node convergence is visible the way
`metadata_generation` is.

## 0.37.2: The torrent engine binds a routable interface, and says so when it cannot (development)

Two magnets sat in `metadata` on node-d for hours with `peers: 0`, `seeds: 0`
and an empty `error`. Nothing was failing; there was simply no socket that
could reach anything. libtorrent's default `listen_interfaces`
(`0.0.0.0:port,[::]:port`) is expanded by its own device enumeration, and on
these nodes that binds `eth0` and loopback but never `wlan0`. node-d's `eth0`
is `NO-CARRIER` - it is the wireless node - so its session held `127.0.0.1:6881`
and `[::1]:6881` and nothing else. node-e and node-c were unaffected only because
their `eth0` is live. A restart did not help: the binding is deterministic, not
a startup race.

- The engine now binds the node's advertised address, which is correct
  whichever device carries it and is already per-node correct in
  configuration. `torrent.listen_interfaces` overrides it in libtorrent's own
  syntax (a device name such as `wlan0:6881` is accepted); `torrent.listen_port`
  defaults to 6881 and is validated nonzero. The decision is
  `torrent_listen_interfaces()` in `macha_core`, not the plugin, so it is
  testable without libtorrent.
- **The plugin never consumed libtorrent alerts at all** - no `pop_alerts`, no
  alert mask, anywhere. A session that bound nothing usable, failed to
  bootstrap DHT, or was refused by every tracker reported precisely nothing:
  the journal held one "plugin loaded" line and the API's `error` field stayed
  empty. `drain_alerts()` now logs listen success/failure, DHT bootstrap and
  port mapping, with peer and tracker churn at debug so it cannot bury them.
  `set_alert_notify` wakes the worker, so a settled manager still drains.
- A session holding only loopback sockets is reported once, plainly, as a
  configuration fault. It is a static property known at startup and it
  invalidates every job on the node at once - the difference between "this will
  never work" and "this is slow", which nothing previously distinguished.

## 0.37.1: A publication with a stale basis replays instead of retrying forever (development)

Two hours after 0.37.0 went out, node-c had one inode that had failed **68
consecutive times** and could never succeed. `parked_publications` read 0,
`cluster.health` read `healthy`, and the only evidence was a DEBUG line every
30 seconds. rsync `--append-verify` had appended to a file whose publication
was still in flight; the entry advanced underneath the writer, and from then on
every retry re-ran an identical, doomed comparison. Three separate defects had
to line up, and all three are fixed here.

- **A stale basis is now replayable, not retryable.** `commit_file` rejects a
  commit when the entry has moved past the basis the handle captured
  (`filesystem.cpp:2248`). For a publication that rejection is permanent - the
  retry keeps the same writer - so it now reports `ESTALE`, which the frontend
  already handles by dropping the writer and replaying the generation from the
  spool against current state. Foreground handles keep `EAGAIN`: they stay
  open, the content genuinely did change under them, and retrying is
  meaningful. Kernel-facing semantics are unchanged.
- **The park budget was arithmetically unreachable.** The density rule ("more
  than N failures inside the window") cannot fire once backoff caps, because a
  window only ever holds `failure_window / max_backoff` attempts. The shipped
  publication policy was 30 min / 30 s = 60 possible attempts against a
  threshold of 100, so a permanently failing file retried forever by
  construction. `RetryPolicy` gains `max_failing_duration` (default 1 h): an
  item that has not succeeded once within it parks, however sparsely it is
  retried, measured over the current unbroken run rather than its whole
  history. This is deliberately *not* `failure_window` - that answers "is this
  flapping?", this answers "is this ever going to work?", and tying them
  together would park every publication whenever the wireless node or the WAN
  link is out for longer than the flap window. Settable per policy from YAML.
- **A long failure run is now visible.** Crossing ten consecutive failures logs
  WARN with inode, path, run length and error, repeating every twenty
  thereafter, and increments `publications_retrying_persistently` - reported on
  `diagnostics.filesystem`. Non-zero means a file is failing repeatedly but has
  not yet exhausted its budget: the state that was previously invisible.

The retry-budget test drives `RetryState::failed()` with simulated time and
asserts the pre-fix policy survives 400 failures across 3.3 simulated hours
without parking, which is the hole itself. The stale-basis test was confirmed
to fail against the old `commit_file`.

## 0.37.0: Background metadata repair no longer wedges the node's writes; ingest runs concurrently (development)

On 2026-09-10 node-e had six torrent ingests all reading `queued`, nothing
running, staging at 3.78 GB of 500 GB, and `cluster.health` saying `healthy`.
A backtrace showed the ingest worker inside `WriteHandle::commit` blocked on
`MetadataManager::mutation_mutex_`, together with nine other threads. The
holder was the maintenance thread: `repair_once()` took that mutex and then,
still holding it, replicated the accepted head to every peer - a blocking RPC
per history hash per peer. One peer that stopped answering turned a background
convergence pass into a stall of every local metadata mutation.

- `repair_once()` releases `mutation_mutex_` across the replication fan-out.
  Replication is idempotent and additive by the reconciliation contract
  ("convergence is replication, not head replacement"), so it needs none of the
  serialisation that discovery, head selection and the baseline commit do.
  After re-taking the lock the pass re-validates that the head it selected is
  still current and abandons itself otherwise, so the baseline commit can never
  build generation+1 on a superseded parent. Discovery and `publish_commit`
  still RPC under the lock - a write *is* its replication - and those calls are
  bounded by the control no-progress deadline.
- Ingest was strictly serial: one worker, `process_job()` to completion before
  the next. It now runs a pool bounded by `ingest.max_concurrent_jobs`
  (default 10, 1..64, applied at start). Jobs are claimed under the lock that
  selects them; catalogue-completion polling has its own thread so busy
  importers cannot starve it; show/pause/resume/cancel/clear are unchanged.
  `GET /api/v1/ingest/status` gains `concurrency.{max_jobs,active_jobs,
  peak_active_jobs}` - without it a queue stalled behind one wedged job is
  indistinguishable from an idle one.
- `WriteHandle::drain_one_extent` could wait forever: `put_impl` spilled a
  silent replica after `write_stall` and sought a replacement, but the spilled
  put still counted as unfinished, so with no replacement available the loop
  spun at 1 ms indefinitely. The extent put now carries the pipeline's
  `DataWorkContext` and fails - retryably, into the existing backoff-and-park
  discipline - once nothing in the pipeline has moved for the no-progress
  budget. Slow-but-moving transfers re-arm the window; only a put where nothing
  at all advances fails.
- A test-only silent-peer fixture, `RpcClient::stall_peer_for_tests`
  (all messages or one type), holds outbound calls unresolved with
  `idle_for()` advancing as it would on a dead link. This is the fault-injection
  hook the backlog recorded as missing; both fixes above are gated by it, and
  each regression was confirmed to fail against the pre-fix code.
- `test_concurrent_reads_during_divergence_produce_one_reconciliation` was
  racing the maintenance loop through the 250 ms metadata cache (a pass between
  the two sibling commits cached one sibling; every reader returned it
  unmerged). It now runs with no cache TTL and measures what its name says.

## 0.36.9: Bound how many files may hold a publication writer at once (development)

node-e held 515,899,392 bytes of publication-owned retained memory for hours,
byte-identical across restarts, at 99.7% of the durable-lower budget, with 137
publications started and none completed. No budget setting moved it: lowering
`fuse.publication_inflight_bytes` from 256M to 96M changed the inflight figure
and left `owners.publication` unchanged, because that setting bounds queue
admission, not writer buffers.

Every byte of `owners.publication` is a `WriteHandle` extent lease. A
publication writer is deliberately retained across clean yields and retryable
failures so a resumed publication never replays spool bytes, and it keeps
those leases for as long as it is retained: one extent buffer being filled,
plus the pipeline. A yield that does not land on an extent boundary leaves one
behind, and publication scheduling is otherwise breadth-first, so the number of
writers holding partial state is simply the width of the backlog. At a 4 MiB
extent, 492 MiB is 123 such leases - against three running workers that can
hold at most three each. Then every writer needed one more extent and none
could release one: hold-and-wait. Any budget fills the same way, which is why
no budget helped.

- **`fuse.publication_max_open_writers`** bounds how many inodes may hold a
  writer, derived so all of them can hold their worst case inside
  `runtime.loader_memory_reserve_bytes` - `loader_reserve / (extent_size +
  publication_pipeline_bytes)`, never below `commit_workers`. A writer waiting
  on the ledger is then only ever waiting for control/viewer work, which
  releases. Past the bound the scheduler is depth-first over the already-open
  set, which is what drains a backlog anyway.
- **The no-progress deadline watched the wrong counter.**
  `data_publication_quanta` increments when a quantum is *admitted*, and on a
  wedged node a failure frees a slot which admits the next file - so every
  failure re-armed every other waiter's window, and the deadline serialised
  into one failure per budget instead of failing every stuck worker. That is
  the "different inode every 30 s, always `attempts=1`" log shape. It now
  watches extent retirements and commits, the events that actually release
  publication memory, reported as `data_publication_progress_events`.
- **The deferred-retry due time now also arms the timer on the non-empty-queue
  path.** Before the bound a non-empty queue always had a running worker to
  notify it; with the bound the queue can be full of inodes that are not
  admissible while the only inodes that could release a writer are backed off.
- Status gains `open_publications`, `peak_open_publications`,
  `publication_max_open_writers`,
  `data_publication_selections_under_writer_cap` and
  `data_publication_progress_events`.

Measured on one backlog, unbounded against bounded at 4: 20 writers open at
once filling 15.76M of a 16M durable-lower budget, 18 retryable failures and
25.1 s wall clock, against 4 writers open, no failures and 6.8 s. On the live
cluster the 8.59 GB spool that had not moved in hours drained completely, every
byte confirmed, with no failures and nothing parked.

Not fixed here and still live: `WriteHandle::drain_one_extent` waits on its
extent future with no deadline and no cancellation check, so a stalled put
blocks publication silently - the same shape one layer down.

## 0.36.8: A wedged publication pipeline can fail, retry and park (development)

Two defects left a node publishing nothing for hours while reporting itself
healthy, with `parked_publications` reading 0 and the spool draining at 0 B/s.

**Reassembly starvation.** `MessageAssembler` could not get a retained-memory
lease to reassemble an inbound frame, threw `process retained-memory RPC
reassembly saturated` and killed the channel, about once a second. Every peer
channel died 1–2 s after connecting, so requests re-dialled constantly and
telemetry - the only consumer that never dials - appeared to vanish, which is
why this first looked like a network fault. The loop is closed: publication
holds its bytes until a peer confirms the write, that confirmation arrives as a
frame which must be reassembled into the same ledger, and the reassembly is
refused because publication is waiting.

`runtime.reassembly_memory_reserve_bytes` (32 MB) gives reassembly a small
dedicated slice. Its placement is load-bearing in both directions: below the
control/viewer waiter gate, because a queued viewer outranks reassembly
unconditionally; above the loader gate and the durable-lower budget, because
those are what it deadlocks against. An earlier attempt gave reassembly
priority over every gate and simply inverted the deadlock, starving
publication on a node receiving from two peers.

**Publication waited with no deadline at all.** The publication
`DataWorkContext` was built without one, so the wait took the unbounded
`cv_.wait` branch and all eight commit workers sat in `ensure_buffer_memory`
holding 492 MB between them. Nothing ever failed, so the 0.30.0
retry-and-park discipline could not see it.
`fuse.publication_no_progress_deadline_ms` (30 s) is a no-progress budget, not
a time limit on publishing: progress anywhere re-arms it, so a slow node is
never failed for being slow, while a pipeline where nothing advances at all
fails with `EAGAIN` and enters the ordinary retry/park path. Zero restores the
old unbounded wait.

Measured before → after: saturation events ~1/s → 0; canonical connections
oscillating 0↔2 → stable; peer telemetry age climbing past 700 s → 1.2–4.7 s.

## 0.36.7: A node stays visible while it is busy, and two title parsers stop lying (development)

Three unrelated faults found the same day, all of them things the operator
could see and the software could not explain.

**Peer telemetry was blanked rather than labelled.** `node_json()` populated
`runtime` only for a sample fresher than `max(heartbeat * 3, 5s)` - 15s here -
so one sample crossing that line removed `uptime_ms`, `rss_bytes`, `load1`,
`process_cpu_percent`, `cpu_cores`, `memory_total_bytes`, `peers_*` and
`rpc_connections_*` in a single step, leaving `"runtime": {}`. On the live
cluster every WAN pair was in exactly that state, with samples ~4.9 minutes
old. Storage and cache figures still go unavailable when stale, because those
are what a consumer sums into a cluster total and a stale one would be a
fabricated number; the runtime figures are honest measurements of the sending
process at a stated instant, and `telemetry_freshness` and `live_age_ms`
already say how old they are.

**A healthy peer could report `metadata_generation: 0`.** The emitter
preferred the membership record unconditionally, so a membership entry
carrying 0 beat fresh telemetry carrying the real generation. Both are
sightings of the same monotonic counter, so it now takes the larger and falls
back to the durable value only when neither source has one.

**Telemetry gossip went quiet exactly when it mattered.** It was sent only
after 2s free of foreground *and* read-ahead work, and then only onto an
entirely idle writer, so a node became invisible to its peers while it was
busy or in trouble. Both gates are gone: gossip runs every tick, and a small
notification (at most 64 KiB, while the writer holds under 1 MiB pending) may
queue behind existing work. It stays on the SPECULATIVE class and the writer
still picks the most urgent frame first, so none of this can delay operational
RPC. The cadence is now `network.telemetry_interval_ms`, default 10s, and a
demand-driven wake still publishes sooner but never more than once a second -
without that floor the loop had no minimum spacing at all, since its wait
returns whenever a peer observation moves the demand counter.

**"Glass Harbour 2049" was catalogued as "Glass Harbour", and rejected.** Any
`19xx`/`20xx` in a filename was read as the release year, so the search title
was truncated and the only candidate TMDB returned - the 1982 film - failed
the year comparison. A number the calendar has not reached is title text, and
both year scanners now say so; `strip_release_noise` also learned `hdrip`,
`xvid`, `divx` and `brrip`, without which the title kept its release tags.

**Music matched nothing when the filename decorated the title.** All 61
unmatched music files reported "no metadata provider match after 4
candidates": `(feat. …)`, `(Live)`, `(Spotify Bonus Tracks)` and the like went
into the MusicBrainz query verbatim and returned no results at all, and the
acceptance threshold of 120 needs an exact agreement on both title and artist
- which the provider's own credit style ("Artist feat. Guest" against
a path saying "Artist") denied. The decorated title is still tried first,
since a remix or live cut is a genuinely distinct recording; an undecorated
search is the fallback when the precise one finds nothing, scoring 85 against
an exact 100, and a primary-artist agreement scores 70. A title-only
agreement still lands at 95 and is still refused.

## 0.36.6: Status reports how much RAM a node has (development)

`runtime.memory_total_bytes` joins `cpu_cores` in the node payload. The
closest existing field was the wrong quantity by orders of magnitude:
`rss_bytes` is this process's own resident set, a few hundred megabytes on a
machine with tens of gigabytes, and under a label reading "memory" it would
have been plausibly and badly wrong.

- **Total, not available.** On Linux "available" is dominated by page cache,
  so a node that has just served a large file looks starved while being
  perfectly healthy - and serving large files is the entire workload here.
- **Display only.** Nothing schedules or ranks on it, deliberately: total RAM
  would prefer a large thrashing node over a small idle one.
- Omitted when it cannot be determined, so a consumer renders "unknown"
  rather than a node claiming to have no memory - the same rule `cpu_cores`
  follows.
- An optional trailing telemetry field, so a node that has not been upgraded
  simply does not report one and needs no coordination during a rolling
  upgrade.

## 0.36.5: Coverage that measures something (development)

`MACHA_TEST_COVERAGE` had been in `CMakeLists.txt` for some time and had never
produced a report. It could not: two independent faults, either of which alone
was enough.

- **It did not link.** `macha_core` was given the coverage compile flags but
  not the link flags, in both the GCC and the Clang branch, so the shared
  library referenced the profile runtime and never resolved it. That is why
  the repository contains no coverage artifact of any kind - not that nobody
  had bothered, but that nobody could.
- **It recorded nothing.** With linking fixed, the first full run reported
  **0.0% across every file the main suite touches, with 377 tests passing**.
  Every case runs in a forked child, and `child_run` leaves through
  `std::_Exit` - correctly, since that is what stops a forked child flushing
  buffers inherited from the parent - but counters are written by an `atexit`
  handler, so a child that never runs one records nothing at all. The children
  now reset counters on entry and dump them before `_Exit`, compiled in only
  under coverage. The reset matters as much as the dump: a child inherits the
  parent's accumulated counts at `fork()`, so without it every case would
  re-report the parent's startup as its own.

`./run-coverage.sh` builds instrumented, runs the suite and reports, taking
the same arguments as `run-tests.sh`. The two toolchains need entirely
different machinery and it selects per compiler rather than asking the
operator to: Clang writes a profile per process, read back with
`llvm-profdata`/`llvm-cov`; GCC writes `.gcda` counters beside the objects,
read back with `gcov`. Neither `lcov` nor `gcovr` is installed on the cluster
nodes, so the GCC summary is aggregated from plain `gcov` output rather than
depending on a tool that would have to be installed on a Pi first.

The build defaults to `Debug`, because at `-O3` inlining makes a coverage
report describe the optimiser's view rather than the code's, and case
deadlines scale 3x for the same reason the sanitizer build scales them.
Documented in `tests/TESTING.md`, which described `MACHA_SANITIZE` in detail
and had never mentioned coverage at all.

Verified on both toolchains. What it does not cover: the subsystem plugins,
since instrumentation here is a per-target property rather than the
whole-program one a sanitizer needs, so plugin-only code reads as uncovered
whether it is tested or not.

## 0.36.4: One API endpoint, stated rather than guessed (development)

**Breaking, and not detectable by looking for a field.** `nodes[].api_host`
and `nodes[].api_port` are removed from `/api/v1/status` and replaced by
`nodes[].api_endpoint`, a complete URL. The absence of `api_host` is
indistinguishable from an old node that never reported it, which is why this
carries a version bump: clients cannot sniff for it.

The pair could not express a scheme, so a client discovering peers had to
invent one - `@machafoundation/core` hardcoded `http://`. That is wrong in both
directions on a TLS deployment: a browser on an HTTPS page blocks every
discovered peer as mixed content, and a native client sends plaintext to a
node the viewer deliberately put behind TLS.

- `catalogue.api.advertised_host` and `advertised_port` become
  `catalogue.api.advertised_endpoint`, a URL. `listen`/`port` are unchanged
  and still describe the inner bind. The two are independent on purpose: with
  a proxy terminating TLS in front of the API, Macha serves plain http on
  `listen`:`port` while clients must be told `https://host:443`, and neither
  the scheme nor the port of the outer address is derivable from the bind.
- A path is rejected at startup with an explicit error. Fronting a node at a
  subpath is not a supported deployment, and the failure it would otherwise
  produce is silent - a client treating the endpoint as an origin drops the
  path and 404s against a node that looks correctly configured, in the one
  deployment that has a proxy.
- Unset defaults to `http://` this node's resolved RPC advertise address and
  the bound API port, so a node with nothing in front of it needs no
  configuration. A bare IPv6 literal is bracketed, since an unbracketed one
  cannot be parsed back out of a URL.
- Telemetry from a node predating this puts a bare hostname in the field.
  That is not an endpoint, so anything without a scheme decodes as "not
  reported" rather than becoming a value a client would concatenate a guessed
  scheme onto.

`nodes[].host` and `nodes[].port` are untouched. They are the RPC address, a
separate plane that is never proxied, and they have a live consumer in the
identity-association reset.

## 0.36.3: Status says how many cores a node has (development)

`load1` and `process_cpu_percent` are both per-core quantities, and this
cluster is deliberately non-uniform hardware. A `load1` of 2.67 is a
struggling two-core box and an idle eight-core one, and a
`process_cpu_percent` above 100 is that same fact stated the other way. Both
numbers have been in the node payload for some time and neither could be
compared between nodes.

- `runtime.cpu_cores` now reports the node's hardware thread count, so a
  consumer can divide by it and get figures that mean the same thing
  everywhere. Requested by the web and React Native client sessions, which
  want to stop handing a transcode to a node that is already saturated -
  the client spent an afternoon routing every session to the slowest node in
  the cluster and producing measurements that described the routing rather
  than the server.
- It is omitted from the payload when unknown rather than reported as zero,
  so a consumer abstains instead of dividing by it.
- On the wire it is an optional trailing telemetry field, so a node that has
  not been upgraded yet simply does not report one. Every node is in that
  position during a rolling upgrade, which is exactly when reading a core
  count out of whatever bytes followed would matter.

## 0.36.2: A complete playlist, and a wait that cannot wedge the node (development)

Two changes that were made together but are independent of each other: the
media playlist becomes a complete VOD list with bounded holds behind it, and
the retained-memory ledger stops charging RPC reassembly against the budget
that reassembly exists to release.

**The playlist.** `media.m3u8` is now a complete `#EXT-X-PLAYLIST-TYPE:VOD`
list - every planned fragment, closed with `#EXT-X-ENDLIST`, served on the
first fetch with no readiness gate and byte-identical on every later fetch of
the same generation. The duration is known because the source was probed, so
this is the spec-correct form, and with `ENDLIST` present a player stops
polling: one playlist fetch per generation instead of hundreds.

`EXTINF` is the plan rather than the measured length, necessarily - an
unproduced fragment has no measured length and a VOD list may not be revised.
That is only honest because 0.36.1 made the plan predict the output exactly;
confirmed client-side on a 1,748-fragment title whose declared durations sum
to the film's duration, with fragment 0 declaring 2 s and delivering 1.96 s.

**The wait.** Because the playlist promises fragments that do not exist yet, a
request for one is held rather than refused - as an explicitly acquired
resource, never an implicit blocked thread, so an async `HttpServer` would be
an improvement rather than a rewrite. Three tests in order: beyond
`segment_hold_window` nothing is working toward the fragment; past
`max_session_holds` the session has had its share; past
`max_concurrent_holds` the node has. Any of them answers immediately, and a
refusal never advances the producer's demand watermark. `init.mp4` takes the
same path, since a playlist served up front sends the client for it before the
muxer has written it.

A refusal is `500 segment_not_ready` with `Retry-After` and `Cache-Control:
no-store`; a broken generation is `503 stream_failed`. That assignment is
deliberately the opposite of what the spec suggests, and the reasoning is
recorded in `docs/streaming.md` because it looks like a mistake otherwise: a
client cannot read the JSON body on a fragment error, so the status is the
discriminator, and a discriminator readable only as a status has to be one
nothing else on the path emits. Every proxy emits `503` for a dead service, so
`503` meaning "hold, stay here" would make a dead node look like a busy one
and suppress failover silently. `segment_timeout_ms` is 6000, under the
tightest client deadline actually read from a shipped artifact (media3's 8000
ms read timeout) rather than from documentation, which was wrong twice.

**The ledger.** Publication holds retained bytes until a peer confirms the
write, and that confirmation arrives as an RPC message which must first be
reassembled into the same ledger. Charged against the same durable-lower
budget the two meet: publication fills it, reassembly is refused, the peer
channel drops, so nothing confirms and nothing is released - and a restart
re-enters it within minutes, because publication resumes from the spool.
Observed live: 508 MB held of a 512 MB budget, 49,680 reassembly refusals, a
576-byte FUSE admission waiting 35 minutes, telemetry 18 minutes stale in both
directions, and a transcode on another node dying with `extent unavailable`
two hops downstream. Reassembly is now exempt from that budget; the control
and viewer reserves still apply and `MessageAssembler` already bounds
incomplete reassembly independently. After the fix the affected node confirmed
40.6 GB and drained its spool from 1.72 GB to 122 MB with no further refusals.

## 0.36.1: A transcode's first fragment is the short one it planned (development)

The early `moov` flush was switched off whenever any stream was transcoded,
because it was driven from the demux copy loop and a transcoded stream's
first packet arrives from an encoder instead. So on transcode the delayed
`moov` was written at the first real fragment boundary and consumed it: the
pipeline produced one fewer fragment than planned, and fragment 0 carried
twice its planned media.

- Each pipeline now records its own first muxed packet, which is true for a
  copied and a transcoded stream alike, so transcode gets the same early
  flush remux has had. Measured on a 100 s transcode: 26 fragments for a
  26-entry plan where it was 25, 11 for 11 where it was 10, and fragment 0
  back to 1.96 s from 6.0 s.
- Time to first fragment improves with it. The short startup fragment
  (`kStartupFragmentSeconds`) exists precisely so the first response is
  quick, and on transcode it had been silently merged away.
- `tests/test_transcode_timeline.cpp` gains the invariant this establishes:
  one fragment per planned entry, and a first fragment that is the short one
  it was planned as. It is the prerequisite for serving a complete playlist
  before anything is published - a plan that cannot predict its own output
  makes such a playlist wrong from its first line. That work is designed but
  not started: see
  `TODO/archive/2026-09-08-bounded-vod-playlist-and-segment-holds.md`.

## 0.36.0: The playlist says what the fragment holds (development)

Built and run from a working tree; no commit carries this number. Its code is in git with 0.36.1 (`7982b32`).

Deployed to all three cluster nodes on 2026-09-08: node-c, node-d and node-e
run an identical binary, verified by hash, with the torrent plugin loading on
each and metadata generations converging. node-c's copy was built on node-d
and shipped as a staged `/usr` tree, since compiling on node-c browns it out.

A transcoded title's playlist described the plan rather than the media, and
nothing had ever compared the two, because no test had ever run the real
encoder. Building the harness that compares them -- the stated Phase 0
prerequisite of the playback resilience plan -- found both defects below on
its first run.

- **A fragment now declares the media it actually carries.** The first flush
  of a fragmented MP4 writes the delayed `moov` and no `moof`, so that planned
  boundary produces no fragment and its media joins the next one. The producer
  already computed the true length for that case (`publish_duration()` carries
  an unproduced boundary into the fragment that absorbed its media); the
  playlist ignored it and emitted the plan instead, and `Segment::duration`
  was written and never read by anything. Measured on a 100 s transcode:
  fragment 0 carried 6.0 s and declared 2.0 s. A player builds its seek map by
  accumulating `EXTINF`, so every later fragment sat four seconds early on the
  timeline for the rest of the title -- seeks landed four seconds off, and the
  further in, the more obviously.
- **The transcode cut carries an unproduced boundary, like remux already did.**
  The remux path was given this on 2026-09-07 for the identical hazard; the
  transcode branch was not, and is the branch every compatibility playback
  takes.
- **A completed generation no longer finishes in an error state.**
  `MediaSegmentStore::mark_finished()` compared fragment count against plan
  entries, so a run that correctly carried a boundary (25 fragments for a
  26-entry plan) recorded an error. `playlist()` withholds a playlist entirely
  once an error is set, so a transcode that had produced all of its media
  ended by serving an empty one, with `exit_code=1`. It now compares published
  media against planned media, which is the invariant the producer maintains.
- **New: `tests/test_transcode_timeline.cpp`.** Drives the real libav pipeline
  with no injected engine, over a synthesized deterministic source longer than
  90 seconds with a non-zero audio start, AAC priming and a seek, and measures
  the published fragments back through libav rather than trusting the
  pipeline's own bookkeeping. Gates stream start alignment, per-stream media
  span, per-fragment declared-vs-actual duration, the accumulated playlist
  timeline, and a clean finish. It does not measure pitch: a resample-ratio
  change of the kind 0.23.8 shipped keeps the timeline honest while changing
  how the audio sounds, and that remains a listening test.
- **New: `MACHA_SANITIZE`.** Builds the whole tree -- core, executables,
  plugins, both test binaries -- under `address`, `undefined`,
  `address,undefined` or `thread`. Whole-tree rather than per-target because
  `macha_core` is a shared library the executables link and the plugins
  `dlopen`; partial instrumentation would leave the interposed allocator and
  the shadow memory disagreeing across that boundary. `thread` with `address`
  is refused at configure time rather than later by the compiler. Case
  deadlines scale automatically under instrumentation (3x ASan, 10x TSan;
  `--timeout-scale` / `MACHA_TEST_TIMEOUT_SCALE` to override), because the
  declared 30/60/120 s deadlines were chosen against an ordinary build and a
  spurious timeout would hide the report the run existed to produce. The full
  suite is green under `address,undefined` with no sanitizer or leak report.

## 0.35.0: Serve the web client at the root (development)

A node can now serve the built web client itself, so the client and the API
it talks to are one origin and there is no second server to deploy,
configure or keep in step.

- New `web:` configuration section. `web.root` names a directory of built
  assets; `web.index` is the document a client route resolves to
  (`index.html` by default); `web.enabled` turns serving off without
  unconfiguring it. Unset by default, and a node with no `web.root` answers
  non-API paths exactly as before.
- A path naming a file under the root is served as that file, with a
  content type, an `ETag` and `Cache-Control: public, max-age=3600`.
  Everything else is answered with the index document under `no-cache`, so
  a deep link reaches the client rather than the server's 404 -- which is
  what a single-page application needs, and the index must be revalidated
  or a deploy stays invisible.
- **The API namespace is never served from here.** Everything under `/api`,
  not merely `/api/v1`, remains the server's, 404s included: an API call
  must not come back as an HTML page that a JSON parser will choke on, and
  reserving the whole prefix keeps a later API version from being swallowed
  by the client's fallback.
- Client assets are served without a bearer token, since a browser has none
  until the client has loaded and asked for one. Only the configured root is
  reachable: request paths are checked one segment at a time and a segment
  that is empty, `.`, `..`, or begins with a dot is refused, so a request
  can neither climb out nor read build leftovers such as `.env`. A refused
  path falls through to the index rather than a 404, so probing cannot be
  used to learn whether a file exists.
- The client is served while local services are still recovering, because
  it is static files and depends on none of them: it loads and shows what
  Status reports rather than failing to load at all. A configured root that
  does not exist answers `503 web_client_unavailable` rather than 404, and
  starts serving as soon as the files appear.

## 0.34.0: The playback contract says what it did

Collects the night's playback work into one release. Four defects, each
found by comparing two sides' idea of the same fact rather than by reading
either side alone, and each invisible for as long as one side stayed
silent (2026-09-07/08).

- A session and the facts endpoint name the container actually served, in
  one vocabulary, for every source the catalogue admits -- see 0.33.2.
- An AAC transcode carries a channel configuration a browser can parse,
  which is what put 5.1 titles back on Chrome and on every Chromium
  WebView -- see 0.33.3.
- `mode` means the whole transform on an update as well as on creation, so
  a client naming one field is not refused for a combination the server
  assembled out of the session's history -- see 0.33.4.
- A refusal says why (`reason`), and the mode table is enforced rather
  than reinterpreted -- see 0.32.18 and 0.33.0.

## 0.33.4: Naming a mode restates the whole transform (development)

A session update naming only `mode` was refused for a contradiction the
server assembled itself. The per-stream and quality instructions stored at
creation outlived the mode they belonged to, so `{"mode":"direct"}` was
judged against an `audio: transcode` the client had never sent in that
request and answered "direct copies every stream". Because the client's
chooser answers most of this library with transcode-and-copy-the-video,
that was every session: the Direct and Remux controls failed for viewers
nearly everywhere, and the failed update tore the session down and dropped
them back to the browse screen (found by the UI session, 2026-09-08).

- `mode` is the shorthand for the whole transform, so naming it now clears
  `video`, `audio`, `max_height` and `max_bitrate` unless the same update
  restates them. An update naming both sets both. This is the rule the
  session already applied internally when asking what a different mode
  would do, and it makes the shorthand mean the same thing regardless of
  what the session was created as.
- Creating a session is unaffected: there is nothing to clear.

## 0.33.3: AAC transcodes carry a channel configuration browsers can parse (development)

A regression from 0.32.19, found by the UI session and reproduced on Bunker
S03E01. Keeping the source's channel layout on the AAC encoder was right in
intent -- a codec change is not a downmix -- but it handed the encoder
5.1(side), which is what E-AC-3 decodes to and is not one of AAC's standard
channel configurations. The encoder then described the arrangement in a
Program Config Element and set `channelConfiguration` to 0, a 26-byte
AudioSpecificConfig with libavcodec's own comment string inside it.

Chrome's MP4 parser rejects that config outright. Per the MSE spec the
failed append ends the MediaSource with a decode error, every later append
fails, and hls.js answers by rebuilding the MediaSource and retrying: the
same 2.4 MB segment was refetched 58 times in 46 seconds behind a spinner.
Safari and the television's native player never saw it, because they take
E-AC-3 copied into MPEG-TS; every Chromium browser and WebView did, which
means the web client and the Android/Google TV host (2026-09-08).

- The AAC encoder is now opened with AAC's standard layout for the source's
  channel count -- the surround pair at the back, not the side. The channel
  count is unchanged and the resampler maps the source into it, so this is
  a relabelling and not a downmix. Measured against libavcodec on the
  cluster: `5.1` gives a five-byte config with `channelConfiguration` 6,
  `5.1(side)` a 26-byte Program Config Element with 0.
- An encoder that opens but still reports `channelConfiguration` 0 is
  refused and reopened as stereo, so an unparseable configuration is never
  served even from a build whose encoder disagrees with this table.
- Seven channels have no standard configuration at all; they are carried as
  7.1 with the eighth channel silent, which loses nothing.
- A runtime test asks this build's own encoder for every channel count from
  1 to 8 and fails if any answers with `channelConfiguration` 0.

## 0.33.2: One file for the container vocabulary (development)

Answering a client's question about `output.container` turned up a source
this server serves and declines to name: the catalogue admits `.avi`,
`.wmv`, `.mpg`, `.ts` and `.m2ts` as video, and the playback container
table knew none of them, so a `direct` session on the six AVI files in the
library reported `"container": ""` while happily serving the bytes. The
two lists were the same truth written down twice, in two files, by two
different pieces of work (2026-09-07).

- New `src/media_containers.{hpp,cpp}` holds the vocabulary: which file
  names are video and which audio, what container a name and a probed
  format mean, the Content-Type for serving a source unchanged and for the
  files a session generates, which codecs fMP4 and MPEG-TS each carry as a
  copy, and which subtitle codecs convert to WebVTT. They are facts about
  file formats, so nothing there takes an engine type, opens a file or
  reads configuration. Adding a format is one row.
- `output.container` and the facts entries now name AVI, ASF, MPEG-PS,
  MPEG-TS, WAV, AIFF and ADTS sources. A format neither table knows is
  reported under libav's own name for it rather than as the empty string,
  so the field is never blank for a source that probed.
- The catalogue now admits `.mka` and `.oga` as audio, which follows from
  the two lists becoming one; playback already served both. No file in the
  library has either extension.

## 0.33.1: Say which container was actually served (development)

MPEG-TS turned out to be the only carriage a 2017 Samsung would play:
copied HEVC black-screened in fragmented MP4 on its native player and was
rejected outright through MediaSource, and copied E-AC-3 stuttered on one
path and was rejected on the other. In MPEG-TS both stream copies play
untouched. The container is therefore a decision worth making and worth
being able to check (2026-09-07).

- The session reports `output.container`: `fmp4` or `mpegts` for an HLS
  session, the source's own container for a `direct` one. It was the one
  instruction a client could ask for and never see confirmed, and the same
  release found two modes being reported as something other than what was
  performed, so a request is not evidence.
- `operations` gains `copy_into_mpegts` beside `copy_into_fmp4`. The two
  containers do not carry the same codecs: TS takes MPEG-2 video and
  MP3/MP2 audio that fMP4 will not, fMP4 takes AV1 and Opus that TS will
  not, and both take H.264, HEVC, AAC, AC-3 and E-AC-3.
- A copy into MPEG-TS the container cannot carry is now refused up front,
  as it already was for fragmented MP4, rather than failing in the muxer.
- A VOD planning or subtitle deadline reports `source_read_timed_out`
  instead of arriving with no reason attached.

## 0.33.0: A mode must describe what it is doing (development)

The operator's ruling on the legal permutations, enforced. `direct` and
`remux` copy every stream; `transcode` re-encodes at least one and may copy
the other. Eleven of the twenty-seven mode/video/audio combinations were
being accepted against that rule, and two of them came back reported as a
mode other than the one requested (2026-09-07).

- `remux` with a stream set to `transcode` is now `400`; it used to be
  accepted and reported as a transcode. `transcode` with both streams
  copied is now `400`; it used to be accepted and reported as a remux. A
  session that names a mode it is not performing misleads everything
  downstream of it, so the request is refused rather than reinterpreted.
- `direct` with a stream set to `transcode`, or with `max_height` /
  `max_bitrate`, is now `400`. Those were silently ignored.
- `remux` with `max_height` / `max_bitrate` is now `400` for the same
  reason: a quality change is a re-encode, and remux copies.
- The mixture is asked for as `{"mode": "transcode", "video": "copy"}`.
- The session's `options` no longer carry per-stream transforms or quality
  into the question they ask about a *different* mode, which would have
  answered "remux unavailable" for a session that had a `max_height` set.

## 0.32.19: The first fragment is one segment, and a transcode is not a downmix (development)

Two faults found by ffprobing what a remux actually emits, rather than
trusting the 201 (2026-09-07).

- The fragmented MP4 muxer delays its `moov` until it has seen a packet of
  every stream, because the (E-)AC-3 sample entry can only be filled from
  one. The flush that writes that `moov` produces no `moof`: the media
  buffered up to it stays buffered and joins the next fragment. That flush
  was landing on the first planned segment boundary, so segment 0 carried
  two segments of media while the playlist declared one, and every later
  segment sat 10 s early on the player's timeline. The `moov` is now
  flushed as soon as every stream has been written, which costs nothing,
  and a boundary that produces no fragment carries its length into the
  fragment that does, so the playlist cannot describe media that is not
  there.
- The AAC encoder was fixed at two channels and 192 kbit/s, so a 5.1 source
  came back stereo whenever the audio was re-encoded. It now keeps the
  source's channel layout, at 64 kbit/s per channel, falling back to stereo
  only if the encoder refuses the layout. A client that asked for a codec
  change did not ask for a downmix.

## 0.32.18: A failure says which failure it was (development)

A node that has lost its path to the cluster can still open its API and
still fail to read a single byte of a film. Until now that came back
indistinguishable from a corrupt file, so a client had no way to tell "ask
another node" from "stop asking anyone" (2026-09-07, node-d partitioned).

- `MediaError` carries a `MediaFailure`: `unreadable` when this node could
  not read the bytes, `unsupported` when the bytes were read and are not
  media this build can demux, `timed_out` when reading missed the deadline.
  libav flattens every read failure into `EIO`, so the underlying read error
  is kept and preferred over libav's account of it.
- The catalogue media profile, the playback facts endpoint and playback
  stage failures all report a `reason` alongside the message:
  `source_unreadable`, `source_unsupported`, `source_read_timed_out`. The
  server states it and acts on none of it.
- The facts endpoint no longer collapses a partly-readable item into a
  `404`. It reports the media it could read and lists the rest under
  `unavailable`, each with its own reason.

## 0.32.17: The catalogue media profile answers with facts, not 503 (development)

The profile endpoint answered `503 profile_unavailable` whenever no profile
had been persisted yet, which made "nobody has looked at this file" look
like "this file is broken". The client's chooser reads that endpoint, so a
title nobody had played was unplayable until a background worker got to it.

- With no stored profile the endpoint now probes at foreground priority,
  persists the result and returns it. `404` means the media is not on this
  node; `422` means the file could not be probed.
- Both priority classes hold: a profile already scanned is returned from
  the persisted copy, and a viewer never waits on background work.

## 0.32.16: Remove client capabilities from the API (development)

The server had been deciding how to play media on the client's behalf,
which is not a server function. It reports what the media is and performs
what it is told.

- `negotiate()` becomes `plan_for(probe, preferences)`. `mode` is required
  and must be `direct`, `remux` or `transcode`; there is no `auto`.
- `ClientCapabilities` and every parser, description and warning built on
  it are gone. The server does not ask what a client can play.
- The media profile gains Dolby Vision profile and base-layer
  compatibility (schema 3), so the client can choose on the facts that
  actually decide the question.

## 0.32.15: Matroska direct play, and a codec list per delivery path (development)

The operator's TV decodes HEVC through its media element and fails it
through MediaSource, and `MediaSource.isTypeSupported` lies about it, so no
client-side probe catches it. One capability list could not say "HEVC yes
for the file, no for the HLS stream", and Matroska sources were never
offered as direct play at all, so an HEVC episode in an mkv was remuxed
into fMP4 and failed to decode (2026-09-07).

- `direct_container` recognises `.mkv`/`.mka` as `matroska` (`mkv` and
  `x-matroska` accepted as spellings), served as `video/x-matroska`. A
  client that lists the container gets the file over byte ranges: no
  remux, no transcode, no MSE.
- `capabilities.hls_video_codecs` narrows the video codecs for HLS
  delivery only; absent or empty it is `video_codecs`, so nothing changes
  for existing clients. The transcode target check uses the same list.
- An explicit `direct` request still hands over the source file whatever it
  is (the client asked for the bytes; it is also the operator's escape
  hatch), but the session's `warnings` list now carries a `containers`
  entry when that file's container was never advertised. A client that sent
  `direct` by default was getting raw Matroska it had not claimed to read,
  and the failure surfaced only as a decode error.

## 0.32.14: The media playlist grows with the encoder (development)

Operator's TV after a mode switch (2026-09-07): "preparing new stream"
cleared in ~7 s, then black for 1 min 38 s. The media playlist was a VOD
list of every planned fragment (1,517 for a feature) and a fragment request
blocked until that fragment was encoded, so a native player that prefetches
deeply waited on the encoder, ~3 s each, for as many fragments as it chose to
read ahead (UI session measurement: 30 fragments ≈ the 98 s).

- The media playlist is an EVENT list of the fragments that exist, closed
  with ENDLIST once the generation has produced its last. A request that
  arrives before the first fragment exists is held (bounded by
  `startup_timeout`) rather than answered 404: an HLS player reports a
  failed playlist load as a network error, and a client that reads such
  errors as node health would see every new generation start with a
  spurious degradation signal. Seeking is unchanged: PATCH
  seek_ms creates a new generation, and the client's timeline comes from
  the session's duration, not the playlist.
- **MPEG-TS segments** for clients that cannot take fragmented MP4: a
  client sending `hls_fmp4: false, hls_ts: true` gets `.ts` segments
  (libavformat's `mpegts` muxer: Annex B H.264/HEVC, ADTS AAC, no init
  segment, `output.format` `mpegts`, playlist version 3 without
  `EXT-X-MAP`). The operator's 2017 Samsung TV plays HLS through Tizen's
  native player, which rendered fMP4 video and dropped the muxed AAC even
  with a correct `CODECS` line; direct play of the same title had sound.
  Fragment boundaries are the same planned cuts as fMP4 (one segment per
  flush before a keyframe).

## 0.32.13: The writer keeps a copy and the second one is prompt; a background effort ceiling (development)

Operator decisions after the import findings (2026-09-07): keep
`min_write_replicas: 1` but make "replicated" a matter of minutes, not of
the repair cursor; give the daemon its own effort ceiling instead of an
external CPU quota; stop cold claims after restarts; statfs must not read 0.

- **Writer-local first copy.** `put_impl` tries the local store first, then
  placement order. Placement alone could make an offsite writer's only copy
  an upload across the WAN, its own viewers read it back across the WAN,
  and its publication rate the link's. Repair still converges the copies
  onto the placement owners afterwards.
- **Prompt second copy.** A put that stopped at the floor queues its object;
  one worker per node pushes it to the first placement owner lacking it, as
  speculative DATA work behind viewers. Until now the extra copies waited
  for the repair cursor, hours on a busy import, and a writer's death in
  that window stranded its recent data (finding #6, 129 files).
  `DistributedStore::prompt_replication_stats()` counts queued/copies/failures.
- **Background effort ceiling.** `maintenance.background_concurrency`
  (default half the hardware threads) bounds loader + speculative DATA
  leases held at once, i.e. how many extents publication and repair are
  hashing, encrypting or transferring together; viewers are never counted.
  Status: `data_resources.background_limit/background_active/
  peak_background_active`. node-c no longer needs the systemd CPU quota.
- **Presence index warmed at start.** `LocalStore` reads the object
  directory names (no stat) into the presence set on start, so the first
  claim on each large file after a restart is no longer a cold stat per
  extent (2.6-16 s per quantum commit); `data_store.presence_index_entries`.
- **statfs never reports 0.** `logical_capacity` falls back to the local
  store's limit/used while the membership view is empty or has no
  capacities (the first seconds after a start showed a 0-byte mount).
- Probe: `bit_depth` is derived from the pixel format when the container
  does not report it (Matroska HEVC), so a 10-bit source no longer relies
  on the transfer alone for the negotiation gate.

## 0.32.12: A master playlist that says what is in the fragments; 10-bit and HDR are not "hevc" (development)

Operator report via the UI session (2026-09-07): on a 2016 Samsung TV
(hls.js 1.6 over MSE on Chromium 47) a Dolby Vision profile 8 title broke
decoding in direct play, and the transcode fallback played picture with no
sound. Checked from the node: the transcode's init segment and fragments
carry h264 + AAC LC, so the server produced audio; but the stream URL
`master.m3u8` answered with the media playlist itself, so no `CODECS`
attribute ever reached the player and it inferred the source-buffer codecs
from the init segment. The TV's advertised capabilities were not logged
anywhere, and it had listed `hevc` for a 10-bit PQ source.

- `master.m3u8` is now a master playlist: `EXT-X-STREAM-INF` with
  `BANDWIDTH`, `CODECS` (RFC 6381 strings from the negotiated plan and the
  probed streams: `avc1.PPCCLL`, `hvc1.P.C.Lnnn.B0`, `mp4a.40.2`, `ac-3`,
  `ec-3`, …) and `RESOLUTION`, pointing at `media.m3u8`.
- Capabilities gain `video_bit_depth` (8-16, default 8) and `hdr`, a list
  of transfer names the client presents (`smpte2084`, `arib-std-b67`; the
  boolean `true` means both). In `auto`, a source deeper than that or with
  an HDR transfer the client did not list is transcoded, and not offered as
  direct play. The probe records `level` and `color_transfer` per stream and the
  session response exposes them on the source streams; `output.video`
  reports what is served (the copied stream's `bit_depth`/`level`/
  `color_transfer`, or `High`/8-bit/`bt709` for the H.264 transcode), so a
  client can tell a downconverted PQ source from a gate that did nothing.
- `session create complete` logs the negotiated video/audio transform and
  codec; the client's capabilities are logged at debug.
- Stored media profiles are schema 2, carrying each stream's `level` and
  `color_transfer` (the catalogue media-profile API reports both). A
  schema-1 profile with a video stream is treated as stale and regenerated
  on its next playback, then republished: the gate compared against the
  stored profile, which had neither field and a zero depth for the Dolby
  Vision title, so a client claiming 10 bits and no HDR was handed the
  copied stream (found by the UI session's one-call check, 2026-09-07).
- Audio copy stays AAC-only. A first cut of this release also copied AC-3,
  E-AC-3 and Opus; the copied E-AC-3 made libavformat's fragmented MP4
  muxer fail its header write (`Invalid argument`: the `dec3` box needs the
  first packet parsed, i.e. `delay_moov`), and every session create from a
  client listing `eac3`, the TV included, answered 503 for about an hour on
  node-e and node-d (2026-09-07 17:17-18:30). (E-)AC-3/Opus copy returns once
  the muxer path handles them; the UI session's two-capability-set check
  (with and without `eac3`) is the acceptance test.

## 0.32.11: Remux is allowed to have long fragments; transcode uses the cores it has (development)

Viewer path, measured first (2026-09-07, all three nodes, 24 h of logs):
every VOD plan was a software transcode. Remux was tried for HEVC titles
on HEVC-capable clients and rejected as `unusable-keyframe-index` although
the Matroska cues were complete (1,533 entries on a 9 GB title). No Dolby
Vision, HDR or HEVC exclusion exists; the rejection came from a
segment-density rule.

- **Remux keyframe rule.** `media_vod::indexed_plan` rejected the whole file
  if any fragment exceeded 3x the target (12 s). Scene-cut x264/x265
  encodes have such gaps routinely. A fragment is now as long as the
  source GOP makes it, up to 90 s; only a tail over 90 s (the partial-index
  case the rule was written for) or a gap over 90 s rejects. The planner's
  rejection line now carries `keyframes=` and `longest_gap_s=`.
- **x264 threading.** `thread_count` was never set and `tune=zerolatency`
  switched x264 to sliced threading: about real time for 1080p CRF 20 on a
  4-core node, so every representation change cost 5-13 s and a mid-file
  seek could not catch up. Now frame-threaded across the hardware threads
  (`streaming.video_encoder_threads`, 0 = all) with a short look-ahead.
- **Short first fragment.** A transcode generation answers its request only
  after its first fragment is encoded; that fragment is now 2 s (later
  ones keep the segment duration), on every start and every seek.
- **Plan cache across seeks.** The VOD plan cache key no longer includes
  the seek position; a hit is re-seeked (`reseek_hls_vod`), so a
  representation change at a new position no longer re-opens, re-probes and
  re-indexes the container.

## 0.32.10: CONTROL retention puts go together, to the nearest replica (development)

0.32.9's phase line on node-c: `metadata retention barrier total_ms=4286
decode_ms=13 collect_ms=1 catalogue_ms=25 data_ms=0 control_ms=4247
control_objects=65`. `retain_control` stored the catalogue graph on each
candidate one object per round trip, and after the local replica took the
candidates in membership (NodeId) order, so node-c pushed 65 small objects
to node-e across the WAN, 65 ms each, inside every catalogue mutation.

- The candidate order is local first, then measured nearest
  (`order_commit_replicas`, moved to placement.hpp so the store and the
  metadata manager share it).
- All puts to one candidate are issued together and awaited together:
  one round trip per candidate instead of one per object.
- `CONTROL retention claim objects=… required=… tried=… retained=…
  total_ms=…` is logged at debug when the claim takes 250 ms or more.

## 0.32.9: Presence is remembered, not stat'ed; the barrier names its phase (development)

0.32.8's barrier line on node-c: `DATA retention barrier ids=3201 nodes=1
total_ms=16317 scan_ms=16048 short=0` for one quantum commit of a 16 GB
file, and 357 ms for the next: the presence scan is a `stat` per extent,
~5 ms each when the import has pushed the dentries out of the page cache.
The bounded verified-loose cache (4,096 entries) could not hold the file.

- `LocalStore` keeps an unbounded in-memory set of loose objects known
  present (installed by this process, or seen by a positive `has()` stat;
  forgotten on remove). `has()` answers from it before touching the disk.
- `Service::retain_metadata_publication` logs its phases at debug when it
  takes 250 ms or more: `metadata retention barrier total_ms= decode_ms=
  collect_ms= catalogue_ms= data_ms= control_ms= data_objects=
  control_objects= outcome=`. node-e and node-c both showed 9-15 s
  `retention_ms` on 93-byte deltas with no `DATA retention barrier` line,
  so the seconds are outside `retain_data()`; the next slow one says where.

Observed while here, for the operator: both writers run
`min_write_replicas: 1`, so a put is durable on one copy and the second is
background repair. That is the mechanism of finding #6 (a writer's death
strands its recent data) and it makes "replicated" a promise repair keeps
later, not the write.

## 0.32.8: The writer's retention barrier fans out in parallel and measures itself (development)

After 0.32.7 the replica-side claim handler read 0 ms and commit fan-out
under 0.6 s on every node, and the `retention_ms` breakdown showed the
remaining seconds inside the writer's own pre-publication barrier
(`DistributedStore::retain_data`): ~1 s per quantum commit on node-c, 4.4 s
on node-e, 6-15 s in the minutes after a restart.

- The per-node claim RPCs (`retain_on`) run concurrently instead of one
  round trip after another; on this cluster that is one 60-200 ms hop
  instead of their sum.
- The local presence checks in `batched_have_objects` and `has_on` no
  longer take a 4 MB DATA loader lease per id: an index lookup owns no
  buffer, and thousands of leases per quantum commit queued the barrier
  behind the node's own publications.
- `DATA retention barrier ids=… nodes=… total_ms=… scan_ms=… short=…
  fallback_claims=… ok=…` is logged at debug when the barrier takes 250 ms
  or more, so the next slow one names its phase.
- `rpc_transport.peer_latency_ms` now samples only the heartbeat pings.
  0.32.7 sampled every control call, so payload size and handler time made
  node-c see its wireless neighbour at 114 ms while the reverse direction
  read 4 ms; ordering by a polluted measure sent commits to the remote site.

Recorded, not changed: capacity placement does not guarantee the writer a
local copy of what it publishes (`ranked(id)` is shard/capacity order), so a
writer's put can be two remote replicas and its viewers read across the WAN;
and re-claiming every extent of a file per quantum grows the retention
journal quadratically over a large file's import.

## 0.32.7: A remote retention claim is not a re-read; commits go to the nearest replica first (development)

The "WAN control-lane starvation" of the full-library import (195-284 s
metadata mutations, `control RPC deadline exceeded`, reconnect churn,
2026-09-07) measured on the live cluster: the link's queueing delay under
load was ~30 ms on a 58 ms RTT, but node-d's `retain_objects` handler took
up to 12.1 s per batch (avg 916 ms) and node-c's 35 KB commits took 9-12 s
against sub-second small ones.

- The replica-side `retain_objects` handler re-read, decrypted and hashed
  every id in the claim batch (`valid()`), serially, inside the writer's
  metadata mutation. A quantum commit re-claims every extent of its file,
  so the replica re-read gigabytes per 32 MB quantum, and with its disk
  saturated by the import that was minutes. It now checks index presence
  (`has()`), as the local claim path has since 0.32.3, and takes no DATA
  admission for the lookup. `have_object` (single, used by repair
  placement) still verifies.
- `publish_commit` ordered replicas after the local one by NodeId, which
  sent every node-c commit across the WAN to node-e before the LAN replica,
  and every node-e commit to the undervolt-prone node-c. The transport now
  keeps a smoothed CONTROL-lane round trip per peer
  (`RpcClient::peer_latency`, exposed as
  `rpc_transport.peer_latency_ms`), and `order_commit_replicas` puts the
  local replica first, then measured peers nearest first, unmeasured last.
- Instrumented: `metadata mutate` log lines carry `retention_ms` and
  `publish_ms`; per-replica store/accept steps over 250 ms (or failing)
  log `metadata commit store|accept replica=… ms=…`; status metadata
  diagnostics gain `mutations`, `mutation_retention_ms_{total,max}` and
  `mutation_publish_ms_{total,max}`.

Still open in this area: congestion-aware pacing of the DATA lane against
control-lane RTT (the link itself was not the bottleneck this time), and the
retention journal growth of re-claiming whole files per quantum.

## 0.32.6: Append-extents deltas, and the covered mountpoint is no longer a trap (development)

Two findings from the full-library import (2026-09-07).

**DLT8 append-extents deltas.** Each 32 MB quantum commit of a large file
re-sent the file's whole extent table (105 KB per quantum for a 13.9 GB file;
124 MB of history per node in 35 min). A file whose extent table only grew is
now carried as its new attributes plus the appended extents (~500 B), with
the base extent count checked on apply. Whole-entry upserts remain for every
other change, and DLT5-7 readers are unaffected until they see a DLT8 frame.
The retention barrier (`retain_metadata_publication`) retains the whole
resulting entry for an append, exactly as it did for the upsert it replaces,
so a touch or a quantum still needs its fresh causal retention dot before the
head advances (two rpc_cluster tests caught the first cut skipping it).

**Seventh finding: writes before the mount go to the host disk.** The FUSE
mount comes up only after local services (20-40 s after the daemon starts).
An rsync launched 25 s after a restart walked the bare mountpoint directory
and wrote 52 GB into a shared host's root disk, hidden by the mount once it
arrived, while Macha reported an idle spool. `fail_closed_mountpoint` only
cleared the directory's mode bits after mounting, which root ignores.

- `prepare_fuse_mountpoint` now runs the guard before the services start:
  it counts entries already under the covered directory (logged as an error,
  exposed as `filesystem.mountpoint_stray_entries`) and sets the immutable
  flag on it (Linux `chattr +i`; `filesystem.mountpoint_immutable`), which
  stops root too and persists across restarts, so the pre-mount window is
  closed for every later start. Verified on the cluster: a tmpfs and the
  Macha mount both attach over an immutable directory; `touch` under it
  fails with EPERM.
- The post-mount mode guard skips chmod when the flag is in place (chmod on
  an immutable inode fails, which would have refused the mount).

## 0.32.5: Spool pacing credits drained quanta, not only retired files (development)

Sixth import finding (2026-09-07 10:30, node-e): while a multi-GB file
published quantum by quantum nothing *retired* from the spool, so the
whole-file retirement rate sample never refreshed; the last small sample
(46 KB/s) stood and the importer's writes were paced to it - 0.3 MB/s on
a link and disk good for 8 - although the spool drained 32 MB at a time.
The drained-quantum credit (`note_spool_publication_progress`) was only
consulted before the first sample existed.

- `reserve_spool_bytes` admits against drained-quantum credit whenever
  there is any, regardless of the rate sample; the rate path remains for
  the rest.

Also measured, not yet changed: each quantum commit of a large file
re-sends the file's whole extent table in its metadata delta (105 KB per
32 MB quantum for a 13.9 GB file; 124 MB of history per node in 35 min).
An append-extents delta operation (DLT8) is the fix and is next.

## 0.32.4: Publications no longer serialize behind one WAN-bound commit (development)

Fifth finding from the full-library import (2026-09-07 04:00, node-c):
after 0.32.3 the store was fine but node-c still published nine extents in
ten minutes with a full spool; six of its eight publication threads sat on
`FileSystem::open_writes_mutex_`, which `commit_write` (and `open_write`'s
truncation, and every namespace batch) held across a whole cluster metadata
commit - seconds each with the WAN in the path - so a node's publications
committed one at a time regardless of `commit_workers`.

- `open_writes_mutex_` now protects only the handle registry and each
  handle's `path_`: `commit_write` snapshots the path under it and commits
  outside; `open_write` truncates before taking it; `apply_namespace_batch`
  runs its mutation first and re-points open handles under the lock after.
  A rename that lands between a commit reading its path and the mutation is
  caught by the commit's own entry check (`removed while open`), the caller
  retries, and rename's fix-up has updated the path by then.

## 0.32.3: A restart is not a write outage; a retention claim is not a re-read (development)

Third and fourth findings from the full-library import (2026-09-07 04:17–04:45,
node-e): after a restart the object store walked its whole tree to reconcile
accounting (4 min on node-c, 25+ min on node-e with the import saturating
the disk) and **every put waited for it** - the spool replay, the import
and node-c's retention claims to node-e all stalled, and node-c's data
publications queued behind the metadata mutation waiting on that claim.
Meanwhile every metadata mutation's retention step re-read, decrypted and
hashed each extent it claimed, holding the store lock long enough that all
16 HTTP workers sat in `LocalStore::has` and `/api/v1/status` did not
answer for 40 s.

- **Clean accounting checkpoints are trusted even when packs exist.**
  `ensure_accounting_dirty()` persists "dirty" before the first mutation of
  a session, so a torn pack tail can only sit behind a dirty checkpoint; the
  "any pack forces a walk" rule was redundant. A dirty checkpoint's figure is
  carried as an estimate while the walk reconciles in the background, and
  puts/removes are admitted against it (`storage accounting estimate` log
  line; the configured `reserve_free` headroom covers the bounded error);
  only pack compaction waits for the exact figure. The walk's total replaces
  the estimate, keeping the larger of the two.
- **A local retention claim checks presence, not content.** `retain_on`
  uses `has()` - the same contract discipline 1 wrote down for durability -
  instead of the full `valid()` re-read of every extent; the scrub is where
  later corruption is found.

## 0.32.2: Namespace batches under an identity; utimens survives publication (development)

Two more findings from the full-library import (2026-09-07 02:30–03:30):

- **The namespace loop committed one operation per metadata commit.**
  Renames and mixed kinds were singleton batches because, after a crash, a
  batch's intermediate effects could not be proven from the final snapshot
  (a re-applied create + rename would overwrite the real file with an empty
  one). rsync's create-temp / utimens / rename per file therefore cost ~3
  cluster-wide commits per file at ~3/s, and every data publication waited
  behind the op naming its file: node-c had 1,690 Music ops queued and eight
  publication threads parked on them with the whole in-flight budget held.
  Now every batch (up to `namespace_batch_operations` / `_bytes`) is
  published as one **atomic** metadata mutation carrying an identity in the
  snapshot's mutation-sequence clock (`MetadataMutationIdentity`: a
  FUSE-derived origin key, value = the batch's first op sequence), journaled
  as a `namespace_batch` record before publishing. Recovery and retry ask
  the clock "did this batch commit?" instead of re-deriving per-op effects;
  `mutate_delta()` applies an identity mutation only if the clock is behind
  it. A batch one op refuses falls back to publishing its head op alone (the
  old semantics) and requeues the rest. 73 recovered rsync-pattern ops now
  publish in one commit (test), and `FileSystem::apply_namespace_batch`
  gained `identity`/`atomic`.
- **A utimens applied after the writes was overwritten by the asynchronous
  publication's own timestamp** (474 of 3,770 imported Music files wrong,
  so a second rsync pass would re-copy them). The FUSE publication now
  passes the inode's current visible mtime to `WriteHandle::set_committed_mtime`,
  and recovery applies pending data metadata before a pending utimens (which
  wins only if it was admitted after the last write).
- Tests: `test_fuse_namespace_loop_batches_rsync_pattern_into_few_commits`,
  `test_fuse_namespace_batch_committed_before_crash_is_not_reapplied`,
  `test_fuse_utimens_after_write_survives_async_publication`; journal
  accounting in three batching tests updated for the identity record.

## 0.32.1: A FUSE write waits for admission; it never returns EAGAIN (development)

Found in the first hour of the full-library import (2026-09-07 02:11, node-c,
4 GB node): publication held 500 MB of the 768 MB process memory budget
while 21,000 small-file operations were pending, six write admissions
timed out at the 5 s request deadline, the mount returned `EAGAIN` to
`write(2)`, and rsync - correctly - aborted the whole import
(`write failed on "…/03 Eddie, Are You Kidding_.m4a": Resource temporarily
unavailable (11)`). The budget would have been released moments later by
publication completing.

- The three FUSE admission waits (write-byte budget, operation-metadata
  budget, process retained memory) are backpressure: a writer now waits,
  in 200 ms slices so shutdown is still noticed (`EINTR`), until admitted.
  The request's own time budget starts *after* admission. A wait longer
  than 5 s logs one DEBUG line per 5 s naming the budget.
- Counters: `write_admission_waits`, `process_memory_admission_waits`
  (alongside the existing `operation_metadata_waits`).

## 0.32.0: Compact history out of the hot path: DLT7, canonical tombstones, conflicts that leave (development)

Discipline 4 of `TODO/archive/2026-09-06-self-healing-disciplines-plan.md`, scoped
by measurement rather than by the plan's premise. `macha-metadata-dump
--stats` (new) on the production head, 2026-09-06 23:30: 2,319,777 encoded
bytes = entries 1,958,969 (of which extent tables 1,768,067 for 36,083
extents; paths+attrs 190,902), **116 standing conflicts 335,749**,
439 tombstones 24,584. Every merge delta carried the whole conflict set
(335,961-byte "deltas"), and 4 of the last 5 reconciliations were 5–8 MB
full frames. Tombstones were 1% and are consumed by GC; the plan's per-node
retirement log is not justified by the data and is not built.

- **DLT7 metadata delta.** A flags byte gives `merge_parents` and
  `conflicts` independent presence, so a conflict-free merge carries its
  new parents and nothing of the standing conflict set (hundreds of bytes,
  not 336 KB); the first write after a merge likewise. Both-sets-changed
  still encodes as DLT6 so a rolling upgrade keeps cheap merges; a pre-0.32
  peer receiving DLT7 falls back to the full record as before.
- **Canonical tombstone order.** DLT7's third flag sorts the tombstone
  vector by ObjectId after applying the edits. Reconciliation always
  produced that order while the primary parent's vector was in append
  order, and pre-DLT7 deltas could not reorder retained tombstones - the
  cause of the full-frame reconciliations. `MetadataManager` canonicalises
  the vector on every mutation (one-time re-sort of a legacy snapshot, then
  stays sorted), so merges are deltas.
- **Superseded conflicts leave the snapshot.** A namespace conflict whose
  path no longer holds the common-ancestor value, or a catalogue-root
  conflict once the root moved on, is decided by that later mutation and
  is pruned at the next commit and at every merge
  (`prune_superseded_conflicts`, `MetadataMergeResult::conflicts_superseded`,
  reconciliation log line gains `superseded=N standing=N`).
- **Same bytes are not a conflict.** Two branches that wrote the same
  content to the same path (type, mode, ownership, size and extents equal;
  mtime/version may differ - two rsync writers publishing duplicate media)
  merge to the deterministic lesser representation instead of a conflict,
  and a pre-0.32 record of that shape settles the same way at pruning.
- **Conflicts are visible and resolvable.** `diagnostics.metadata.{conflicts,
  namespace_conflicts, catalogue_conflicts, tombstones, conflicts_superseded,
  conflicts_resolved}`; `GET /api/v1/manage/metadata/conflicts` lists the
  standing set with both alternatives; `POST …/conflicts/{id}/resolve?choice=left|right|base`
  installs one and drops the record in a single commit.
- `macha-metadata-dump --stats` materialises each reconstructible head and
  attributes its encoded bytes to entries/extents/tombstones/conflicts,
  with a conflict classification.
- Tests: `test_metadata_dlt7_presence_flags_round_trip`,
  `test_metadata_merge_over_append_ordered_tombstones_is_a_delta`,
  `test_metadata_superseded_conflicts_leave_the_snapshot`; the two DLT6
  tests now expect DLT7 without the conflict set.

## 0.31.0: Recovery resolves, it does not refuse (development)

Discipline 3 of `TODO/archive/2026-09-06-self-healing-disciplines-plan.md`. Local
durable state is replayed on every start, so anything recovery *refuses*
it refuses forever: the node either restarts in a loop or re-raises the
same fault on every boot. Found on the cluster on 2026-09-06: node-c
(inode 922, 183 MB) and node-e (inode 2333, 6 GB) had a recovered
publication whose file had left the namespace - `error=missing` on every
boot, the inode poisoned, the spool kept, and the operation journal pinned
open at 132 MB / 178 MB and re-parsed each start, with twenty benign
`accepted data completion without published prefix` WARNs each time.

- **FUSE operation journal loader never refuses a frame.** A frame that
  does not fit the state so far - duplicated marker, marker whose
  operation is gone, non-monotonic sequence, unknown record type, undecodable
  payload - is skipped and counted (`journal_recovery_skipped_frames`), with
  one `WARN` per distinct reason. A re-journaled inode descriptor now
  replaces the earlier one instead of being a fatal duplicate. A checksum
  failure before EOF (durable middle-of-journal corruption) quarantines the
  tail to `<journal>.corrupt.<ts>.<pid>`, truncates, and starts from the
  good prefix (`journal_recovery_quarantined_bytes`); spool bytes whose
  operations were in the tail are preserved as orphans. `done` markers
  without the redundant `published` proof are DEBUG and a count in the
  recovery summary line, not a WARN each.
- **Operations for an inode with no descriptor** are retired with journaled
  `namespace_done` / `data_abandoned` markers and counted
  (`recovery_dropped_operations`); the spool is preserved as an orphan.
  Formerly fatal.
- **A publication whose file is no longer in the namespace is abandoned**
  (journaled, spool retired, `publications_abandoned`, one `WARN` with the
  last path and unpublished bytes) instead of poisoning the inode until an
  operator acts. Nothing an operator could do with it existed anyway; now
  the journal can reset once the rest of the backlog drains.
- **Path-collision loser is really re-journaled.** 0.28.3's fix stamped the
  loser with the current epoch before re-journaling it, so the re-journal
  was a no-op and the collision was re-resolved on every boot.
- **Metadata journal:** a frame that fails authentication or does not fit
  the CAS chain anywhere in the file ends the replayable prefix - the tail
  is quarantined and truncated like a torn append - instead of throwing out
  of the constructor and quarantining *every* metadata file (checkpoint,
  history, heads) over one frame. **Metadata history:** a frame that cannot
  be authenticated or decoded is skipped and counted; dependent heads are
  repaired live from peers as before.
- Status: `diagnostics.filesystem.{journal_recovery_skipped_frames,
  journal_recovery_quarantined_bytes, recovery_dropped_operations,
  publications_abandoned}`.
- Tests: `test_fuse_journal_fuzz_every_frame_mutation_still_starts` (every
  frame × truncate/drop/duplicate/corrupt, the frontend starts each time),
  `test_fuse_recovery_abandons_publication_for_file_removed_from_namespace`
  (second boot is clean), `test_fuse_durable_journal_skips_unbacked_data_done`
  (was `..._rejects_...`), `test_metadata_journal_mid_frame_corruption_truncates_not_reseeds`;
  the scanner model test now expects `corrupt_frame_offset`.

## 0.30.0: "Not yet" never becomes "forever": retry budgets, parking, progress gates (development)

Discipline 2 of `TODO/archive/2026-09-06-self-healing-disciplines-plan.md`. Every
"try again later" in the daemon now has either a budget or a progress
condition, so a fault that does not clear cannot hold a queue, a thread or a
restart loop indefinitely. The proven cases from 2026-09-06: a FUSE
publication retried the same refused barrier ~35/s for hours; node-c was
killed by the 120 s startup gate eight times in a row while replaying a
5-minute journal; `accept_metadata_commit` calls sat "active while peer
health is monitored" for 150–230 s.

- **`RetryPolicy` / `RetryState`** (`retry_policy.hpp`): one shared budget
  shape - `max_failures_in_window`, `failure_window`, exponential
  `initial_backoff`→`max_backoff` - used by the subsystem supervisor (whose
  `SubsystemRetryPolicy` is now an alias) and everything below.
- **FUSE data publication backs off, then parks.** Each inode carries its
  own `RetryState`; a transient failure re-queues it after a per-inode
  backoff (the fixed 100 ms sleep is gone, and `admit_deferred` skips inodes
  still backed off so others publish at full speed). When the budget
  (`fuse.publication_retry_*`, default 100 failures in 30 min) is exhausted
  the inode is **parked**: bytes stay in spool+journal, it leaves the loader
  queue, one `WARN` line is logged. Operators see it in
  `diagnostics.filesystem.parked_publications` and
  `GET /api/v1/manage/filesystem/parked-publications`, and resolve it with
  `POST .../{inode}/retry` or `.../{inode}/abandon`.
- **FUSE namespace loop** uses the same budget (`fuse.namespace_retry_*`)
  instead of a fixed 50 ms→5 s ladder; because the queue is ordered it
  cannot park, so on exhaustion it reports the blocking operation as
  `EAGAIN` in `namespace_blocked_op` and keeps retrying at the ceiling.
- **ENOENT during publication is re-derived, not assumed.** A publication
  that finds its inode unnamed retries while the namespace still has a
  rename queued/in flight for it or the decoded view still shows the path,
  and is terminal only when the file is genuinely gone. (Fixes the 1-in-4
  `recovers_ordered_mutations` failure where a rename the loop had not
  learned yet poisoned the inode.)
- **Startup gate on progress, not elapsed time.** Journal parsing, delta
  application, snapshot decode, storage accounting and readiness stages tick
  `note_startup_progress()`; `Service::wait_services_ready` kills the process
  only when that counter is silent for `service_startup_no_progress_ms`
  (120 s). `service_startup_timeout_ms` is now an optional ceiling and
  defaults to 0.
- **RPC no-progress deadline.** `RpcClient::call` takes a
  `no_progress_deadline`; `NodeRuntime` applies
  `network.control_no_progress_deadline_ms` (30 s) to control calls and
  `data_no_progress_deadline_ms` (0, off) to object transfers. Past it the
  request is cancelled and fails with `RPC made no progress for N ms ...;
  cancelled for retry`, which callers already treat as transient.
- Tests: `test_fuse_publication_backs_off_then_parks_for_operator`,
  `test_service_startup_gate_waits_while_recovery_progresses`,
  `test_rpc_call_fails_after_no_progress_deadline`; `config_for` now sets
  fast retry budgets for the suite.
- Renamed `FuseFrontend::abandon_corrupt_data` → `abandon_data` (it is also
  the operator abandon path now).

## 0.29.0: Durability is re-derived from disk, not asserted from a dead token (development)

Discipline 1 of `TODO/archive/2026-09-06-self-healing-disciplines-plan.md`. The
proven 2026-09-06 wedge: node-c had placed 13 extents of a 13.9 GB file on
node-e; node-e was restarted; from then on every barrier node-c ran was refused
with `storage durability epoch changed` and retried, at ~35/s, forever - the
batch named a placement token that died with node-e's process, while the bytes
sat on node-e's disk the whole time. Restarting *any* node did this to every
in-flight publication elsewhere that had already touched it.

- **Wire.** `object_durability_barrier` accepts an optional trailing list of
  object ids. On an epoch mismatch *with* ids the peer no longer refuses: it
  checks each id on its own disk (`StoragePool::reassert_durable`), flushes
  the holding backend on its current incarnation, and replies with the
  present ids and fresh `(epoch, domain, generation, backend_instance)`
  tokens. Without ids (a pre-0.29 requester) it refuses as before.
- **Client.** `DistributedStore::durability_barrier(DurabilityBatch&)` -
  now non-const - probes every peer whose replica answered `epoch changed`
  (and re-derives locally when its own backend was reopened), re-stamps the
  batch in place so the next barrier is ordinary, and reports only the ids a
  peer genuinely no longer holds through the new `unsatisfiable` out-param.
  One INFO line per re-derivation on each side.
- **Writer.** `WriteHandle::commit()` re-puts an unsatisfiable extent from a
  local copy when there is one, and otherwise fails with `ESTALE`, which the
  FUSE frontend treats as "discard the provisional writer and replay this
  generation from the spool" - the WAL is the one place the bytes are
  guaranteed to be. The same dead batch is never retried.
- Durability contract, written down: an object present on a node after a
  restart is durable - the pack index is rebuilt from disk on open and the
  probe flushes the current incarnation before answering. See
  `docs/operations.md`, "Durability tokens and restarts".
- Tests: `storage_v18/test_durability_barrier_rederives_placement_after_peer_restart`
  (restart a peer; barrier succeeds; batch carries the new epoch; nothing
  re-sent) and `…_reports_objects_a_restarted_peer_lost`. The test harness
  gained `StorageClusterNode::restart()`.
- **Same discipline, FUSE side.** A data publication that hits ENOENT used to
  decide "race or dead file?" from the inode's own bookkeeping, and could
  poison the inode as terminal while a rename it had not yet learned about
  was landing - one run in four of
  `test_fuse_durable_journal_recovers_ordered_mutations`, the extra barrier
  work having widened an old window. It now re-derives the answer: retry
  while any namespace op is in flight/queued/unconfirmed or the inode's
  `published_path` exists in the decoded view; terminal only when the file is
  genuinely gone from the accepted namespace (which
  `test_fuse_terminal_recovery_failure_is_not_readmitted` still requires).
  Terminal publication failures now log at WARN, not DEBUG.
- **Transient is not lost.** The first live run re-put - then replayed from
  the spool - a file's extents because the barrier ran during the six
  seconds node-e was restarting and got `send: Broken pipe`. A barrier now
  reports an id as unsatisfiable only when every failed replica answered
  *definitively* (absent after probe, unknown peer, reopened local backend);
  transport failures, a peer mid-restart and a pre-0.29 peer are "ask
  again". `test_durability_barrier_treats_an_unreachable_peer_as_transient`;
  the failure line carries `transient=yes|no`.

## 0.28.3: Linear tombstone replay; a node could not start after 0.28.2 (development)

Found by 0.28.2 itself. Until this morning a conflict-free merge delta was
always rejected and stored as a 15 MB full snapshot, so cold replay never
applied one. 0.28.2 made those deltas replayable - and node-c, restarted a
few hours later with two accepted heads whose chains contained merge deltas,
never came up again: `service startup stalled after 120000ms …
metadata=recovering`, eight times in a row. `gdb` put the recovery thread in
`MetadataReplica::load_heads → materialized_locked →
apply_metadata_delta_in_place` for the whole 120 s.

- **Cause.** `apply_metadata_delta_in_place()` ran `std::erase_if` per erased
  tombstone id and `std::find_if` per upserted one over the entire garbage
  vector. This namespace has ~1,600 files and ~270,000 tombstones (that's
  what the 15 MB snapshots are), and a reconciliation unions both branches'
  tombstones, so its delta carries 45–65 k of them: ~10¹⁰ comparisons per
  frame on a Pi, i.e. minutes, versus a 120 s startup budget.
- **Fix.** Erases go through a set, upserts through an id→index map: one pass
  each. Semantics are unchanged (all tombstones with an erased id go,
  retained order is preserved, an upsert replaces the first match in place,
  new ones append in delta order) and the exact-reconstruction checks that
  gate every stored delta still hold byte-for-byte.
- Regression: `storage_metadata/test_metadata_delta_tombstone_edits_are_linear`
  - a 200 k-tombstone snapshot with a 60 k-edit delta must replay in bounded
  time and match a naive reference on the same edits.
- **Second start blocker, hidden behind the first.** Once the replay was
  fast, node-c came up, then exited two seconds later, every 7 s:
  `FUSE journal recovery produced duplicate namespace path
  /TV/Big.Blunders.S01E01…mkv`, thrown from `initialise_namespace()` on a
  durable journal - so deterministic, and the node could never return.
  Recovery now resolves two inodes on one path the way a live rename-over
  does (a journaled inode outranks a snapshot-seeded one; between journaled
  ones the later namespace sequence wins; the loser is detached, keeps its
  data ops, and is re-journaled without the path), logging both at WARN.
  On node-c the WARN named the pair: `kept_inode=11240 seq=3803` (the file
  as re-written this afternoon) versus `detached_inode=7270 seq=2758` (the
  same path's earlier inode, still holding a 398 MB unpublished spool from
  03:56) - a create-over whose displaced inode kept the path in its journal
  descriptor. Why the displacing op did not transform it at recovery is not
  yet known. No unit test yet: the collision needs a hand-built journal, and
  the live journal (backed up) is the reproduction.
- Operational note: node-c was brought back with a temporary
  `service_startup_timeout_ms: 1800000` in `/etc/macha/macha.yaml` (backup
  `macha.yaml.bak-20260906-startup`); remove once 0.28.3 is on the node.
  Its FUSE journal is backed up as `/etc/macha/fuse-operations.log.bak-20260906-dup`.

## 0.28.2: Compact deltas for merges and the write after them (development)

Built and run from a working tree; no commit carries this number. Its code is in git with 0.28.3 (`f65bde4`).

`WARN local metadata delta rejected; retrying full record generation=N` had
been firing on every node for days, and the 0.27.0 theory that it was an
evicted parent did not survive contact with the 0.28.0 processes. The 24 h
journal on node-c split perfectly: every `histories reconciled …
history_body=delta conflicts=0` was preceded by the WARN, no `conflicts=1`
or `full` reconciliation ever was. `macha-metadata-dump --all` then showed
the same merges stored as 15 MB `full` frames on the *peers* too - peer
rejection only logs at DEBUG, which is why the incident note believed peers
accepted them.

- **Cause.** DLT6 writes `replace_merge_parents` and `replace_conflicts` as
  bare lists, and the decoder reads an absent set back as "replace with
  nothing". A reconciliation whose parents share an unresolved conflict
  changes `merge_parents` but leaves `conflicts` as they were, so
  `metadata_delta()` sent only the former; the replay dropped the standing
  conflict, the exact-reconstruction check in `MetadataReplica::store_commit()`
  failed, and every replica - local and remote - fell back to the full
  snapshot. With a standing conflict set (the cluster has had one for days)
  that was every conflict-free merge, ~60 a day, 15 MB × 3 replicas each.
- **Fix.** `metadata_delta()` sets both replacements or neither, and
  `encode_metadata_delta()` refuses a DLT6 delta carrying only one. No wire
  format change; every DLT6 body already on disk was accepted only because
  it reconstructed correctly, so it stays valid.
- **Also.** The first ordinary write after a merge was forced to a full
  snapshot (`clear_merge_parent_topology`, a DLT5-era rule from 0.19.0 that
  predates DLT6 being able to clear `merge_parents`). On node-c that was 42
  of 212 commits in one day at 3–32 s each, on the FUSE write path, plus a
  15 MB frame per replica. It is now a compact delta, for both the diffing
  and the exact-delta (`mutate_delta`) callers.
- `MetadataReplica::store_commit()` logs why a delta body was rejected at
  DEBUG (`parent-not-materialized`, `succession`, `payload-mismatch`,
  `identity-mismatch`) - the full-body fallback used to leave no trace.

### FUSE mount could stop adopting the cluster namespace, permanently

Seen on node-c while verifying the above: six directories created on node-e
were in node-c's replica, in its `MetadataManager` decoded view and in
`GET /api/v1/manage/filesystem?path=/`, but never on `/mnt/machamedia`, for
two hours and across three restarts. Every namespace queue counter was clean.

- **Cause.** `refresh_namespace_if_stale()` refuses to adopt a newer view
  while any published namespace op is *unconfirmed*, and confirmation meant
  "the op's effect is visible in the current snapshot". A recovered op whose
  effect had since been overwritten (a peer's write, a reconciliation, a
  later local op) could therefore never confirm, and one such op blocked
  adoption of everything, forever. The instrumented build said so in six
  seconds: `FUSE namespace refresh deferred reason=unconfirmed`. On rollout
  the recovery log named the culprits: node-c `seq=149 kind=chmod`, and
  node-e - which nobody had suspected - `seq=1170 kind=create`, each parked
  on a 20–40 k-op data backlog. Two of three mounts were stale.
- **Fix.** A published marker means the backend held the op durable at the
  metadata write floor, which always includes this node's replica, so
  recovery now retires every published op (logging at INFO the ones whose
  effect is no longer visible, with sequence/kind/path). Live confirmation is
  now "a decoded view at or past the generation the op was committed in is
  available" (`NamespaceOp::published_generation`), with effect visibility
  kept only as the fast path for a lagging view.
- **Observability.** `refresh_namespace_if_stale()` logs each deferral
  reason once per revision (`namespace-queue`, `no-view`, `unconfirmed` with
  the head op's identity, `view-not-newer`, `queue-race`) and each adoption
  (`FUSE namespace adopted revision=… generation=… new=… detached=…`);
  `/api/v1/status` `filesystem` diagnostics gain
  `namespace_refreshed_revision` / `namespace_available_revision` -
  refreshed < available is the definition of a stale mount.
- Regression:
  `filesystem_fuse/test_fuse_recovery_retires_published_namespace_op_whose_effect_was_superseded`.
- Tests: `storage_metadata/test_metadata_merge_delta_preserves_standing_conflicts`
  and `…/test_metadata_delta_child_of_merge_commit_reconstructs` (both fail
  before the fix at exactly the conflict check);
  `rpc_cluster/test_service_same_generation_sibling_notice_triggers_reconciliation`
  now also asserts the write after the merge is stored as a delta.

## 0.28.1: Say when a subsystem plugin loads (development)

Found by deploying 0.28.0: the successful load was the only outcome the
supervisor did not log. Refusals, faults and non-plugin files each had a line;
a plugin that loaded and started had none, so confirming that a freshly
deployed `libmacha-torrent.so` had actually been picked up meant reading
`/proc/<pid>/maps` - `GET /api/v1/status` needs an authenticated call, which
is not what you reach for at 2am.

- `SubsystemSupervisor` now logs `subsystem plugin '<name>' loaded and running
  path=<file>` at INFO when a subsystem starts, including after a restart
  following a fault, and `subsystem plugin '<name>' loaded but its capability
  is not enabled on this node path=<file>` when a plugin declines. Every
  terminal outcome of a load now has exactly one line.
- Both are asserted in `subsystem_supervisor/test_subsystem_supervisor_loads_and_stops_a_real_plugin`
  and `…_reports_a_declining_plugin_as_unavailable`.
- Build fix carried from the 0.28.0 rollout: `subsystem_registry.cpp` used
  `std::unique_lock` with only `<shared_mutex>` included. libc++ provides it
  transitively, libstdc++ does not, so every cluster node failed to compile.

## 0.28.0: BitTorrent acquisition moves into a real plugin (`libmacha-torrent`) (development)

Built and run from a working tree; no commit carries this number. Its code is in git with 0.28.1 (`6f75081`).

Phase 1 of `TODO/archive/2026-09-05-subsystem-plugin-isolation-plan.md`. The download
engine and its whole libtorrent linkage now live in a `dlopen`'d module
instead of inside `macha_core`, so whether a node can acquire over BitTorrent
is a runtime fact - the plugin file is present or it isn't - rather than a
property of how the binary was compiled. **Deployment change: installs now
ship `<libdir>/macha/plugins/libmacha-torrent.so` alongside the executable
and `libmacha_core`; a node that gets only the new binary loses torrent
support until the plugin is copied too.**

- **Split.** `torrent.cpp` became `torrent_common.cpp` (core: job value types,
  the API/wire JSON, the URI sanitisers and the Torznab search client - none
  of which touch libtorrent) and `torrent_manager.cpp` + `torrent_plugin.cpp`
  (the plugin). Core addresses the engine through the new abstract
  `TorrentService` (`torrent.hpp`) only; `TorrentManager` is no longer
  nameable from core. The inline `MACHA_HAVE_LIBTORRENT` branches are gone:
  the file only exists in a build where libtorrent was found.
- **Capability lookup.** New `SubsystemRegistry` (`subsystem_registry.hpp`):
  a plugin publishes what it provides, core looks it up. It hands out a
  `std::shared_ptr`, not a reference, because a supervised subsystem is
  destroyed and reconstructed in place on fault and an HTTP handler already
  inside it must not be left holding a dangling pointer. `SubsystemContext`
  gained the references the migration actually needs (`node`, `ingest`,
  `registry`), and `SubsystemSupervisor::start()` now takes the context,
  since none of those exist when `Service` is constructed.
- **Absent is not broken.** A plugin factory that returns no instance now
  means "this node is configured not to run this capability" (`torrent.enabled:
  false`): Status reports `unavailable`, with no retry and no backoff, as
  distinct from a plugin that threw. `/api/v1/torrents/*` answers 503 rather
  than assuming the engine is there; `/torrents/search` keeps working, since
  the Torznab client is core's own. `build_available` in
  `/api/v1/torrents/status` keeps its name and now answers the runtime
  question. Config validation no longer rejects `torrent.enabled` on a build
  without libtorrent - that is no longer a build-time fact.
- **No `dlclose`.** Unmapping a plugin invalidates everything of it that
  outlives the instance - a `shared_ptr`'s deleter and control block, a
  vtable, a `std::function`. Closing the library on supervisor stop segfaulted
  `rpc_cluster/test_ingest_torrent_jobs_visible_and_actionable_from_non_owning_node`
  on exactly that: the last `shared_ptr<TorrentService>` released after the
  unmap. Handles are now kept for the process lifetime (a restart after a
  fault re-creates the instance from the still-loaded library); loading a new
  *build* of a plugin without restarting remains out of scope. A library with
  no entry symbol is still closed immediately - nothing of it was ever called.
- **Tests** load the real module through the real entry symbol, never a
  linked-in `TorrentManager`: `hydration_catalogue/test_torrent_failed_ingest_retry_and_pause_intent`
  drives the plugin's `Subsystem` directly (it must act on restored state
  before the worker starts), `rpc_cluster/…_from_non_owning_node` goes through
  a full `Service` with `plugin_path` pointed at the build tree, and new
  `hydration_catalogue/test_acquisition_api_without_a_torrent_plugin_reports_it_absent`
  and `subsystem_supervisor/test_subsystem_supervisor_reports_a_declining_plugin_as_unavailable`
  cover the absent and declined paths.

FUSE is unchanged and still linked into the executable; that is Phase 2.

## 0.27.0: Root cause of "accepted metadata head cannot be reconstructed", fixed; broken heads now repaired live instead of quarantined (development)

The 0.26.1/0.26.2 outage was bounded but not explained. This release pins the
cause from the quarantined on-disk state of every affected node, removes it,
and changes what a node does if a head ever fails to reconstruct again for
any other reason. Protocol addition (one new control message), hence the
minor bump; older peers reject the new message by resetting the connection,
which the caller treats as "that peer cannot serve it" -- mixed-version
clusters keep working, they just cannot repair *from* an old peer.

- **Root cause (confirmed on disk, three occurrences).** A reconciliation
  merge commit is numbered `max(parents)+1` with the lower-hash parent as its
  primary (`MetadataManager::read_group()`), so its delta body legitimately
  sits several generations above that parent. Every history *writer*
  (`store_commit`, `import_history`, `load_history`) accepted that, and the
  existing test `test_merge_delta_primary_may_precede_merge_generation`
  encoded it as allowed -- but both *reconstruction walks*
  (`materialized_locked()` and `materialized()`) required exactly `parent+1`.
  The writer's own validation never noticed because it applied the delta to
  the parent straight from the materialization cache. Result: a merge commit
  durably written, hash-verified, readable only while it stayed in the
  64-entry cache, and permanently unreconstructable the moment it was
  evicted -- and since it was an accepted head, every reconciliation that
  could have folded it away had to materialize it first. Evidence: node-e's
  and node-c's quarantines both hold head `5e6ae738…` gen **8010** as a
  delta over parent `37d691c7…` gen **8004**; node-d's 2026-09-04 quarantine
  (25 GB) holds the identical shape (head 4969 → delta gen 4964 over gen
  4957, 22 such frames). The old test passed only because the reopened
  checkpoint happened to *be* the merge head, which seeded the cache.
- **Fix.** One succession rule, one implementation:
  `metadata_delta_succession_valid(parent, child)` (`metadata.hpp`), used by
  all three writers and both readers. The record hash binds the generation,
  so the walk only ever needed monotonicity. Every existing quarantined
  history on the cluster is fully reconstructible under it (verified with
  the new `macha-metadata-dump` tool below: `anomalies=0`, every head
  `reconstructible=yes`).
  Regression test: `test_merge_delta_with_generation_gap_reconstructs_after_cache_eviction_and_reopen`
  fails on 0.26.x at the very first `accept_commit` of the merge with a
  1-byte materialization cache.
- **Startup no longer throws the replica away over one head.**
  `MetadataReplica::load_heads()` used to throw on any unreconstructable
  certificate, sending the constructor down the recovery-seed path:
  `checkpoint.meta`/`history.log`/`heads.meta`/… all quarantined (450 MB on
  node-e, 830 MB on node-c, 25 GB on node-d) and the node reseeded from the
  persistent cache. Now the certificate is kept, the head is flagged
  (excluded from reads via the 0.26.1 cooldown), and one `ERROR` names the
  exact break (`diagnose_unreconstructable_locked()`: not indexed / parent
  absent / succession violated / cycle / unreadable frame / replay hash
  mismatch). A certificate whose *materialized* generation disagrees with it
  is still fatal -- that is a forged certificate, not a missing dependency.
- **Live repair, no restart.** New maintenance step
  `MetadataManager::repair_unreconstructable_heads()`: for each flagged head,
  ask each reachable peer for the record as a self-contained full body
  (`get_metadata_history_record = 41` → `MetadataReplica::
  full_history_record()`; the existing `get_metadata_history_entry` returns
  the peer's *stored* frame, which may be exactly the delta the caller cannot
  replay) and `MetadataReplica::reanchor_history()` it: append a full frame,
  re-point the index at it (history is append-only; `load_history()` now
  prefers a full frame over a same-identity delta rather than throwing
  "duplicate"), re-verify the acceptance certificate against the repaired
  record, clear the flag. A repair is reported as such even if a *different*
  flagged head still makes the materialized-head refresh throw.
  Tests: `test_unreconstructable_accepted_head_is_kept_at_startup_and_reanchored_live`
  (startup flagging, re-anchor of an absent head, refusal of a forged record,
  in-place supersession of an indexed frame, restart preferring the full
  frame) and `rpc_cluster/test_unreconstructable_accepted_head_is_repaired_live_from_a_peer`
  (the wire path end to end).
- **Diagnosis and the throw message.** `accepted metadata head cannot be
  reconstructed` now carries `hash=… reason=…`; the first failure of an
  episode logs one `WARN … excluded from reads pending live repair` with the
  same diagnosis. Both retry sites share the cooldown constant instead of
  duplicating it.
- **`macha-metadata-dump`** (`tools/metadata_history_dump.cpp`, installed
  next to `macha-metadata-repair`): read-only forensic decoder that never
  constructs a `MetadataReplica`, so it can examine a quarantined
  `*.corrupt.<ts>` directory: decodes `heads.meta`, walks every `history.log`
  frame, reports anomalies and legitimate generation-gap deltas, and for each
  accepted head walks the delta chain with the production predicate and
  names where materialization would fail. This is how the root cause was
  proven.
- Not changed, documented for the next person: `WARN local metadata delta
  rejected; retrying full record generation=N` precedes every reconciliation
  on the merging node -- the merging node stores each merge as a 15 MB *full*
  snapshot while shipping the compact delta to its peers. That is why
  history.log reached 25 GB on node-d. Separate issue; see
  `TODO/archive/2026-09-06-unreconstructable-accepted-head-retry-storm-incident.md`.

## 0.26.2: Bound the second, separate retry storm from the same 0.26.1 failure mode (development)

Built and run from a working tree; no commit carries this number. Its code is in git with 0.27.0 (`1c686fc`).

Found while writing up 0.26.1's own follow-up notes, not by further live
reproduction: a *second*, independent code path hits the same "cannot accept
this peer's metadata certificate" condition and was not covered by 0.26.1's
fix.

- `MetadataManager::read_group()`'s peer-certificate-survey loop
  (`metadata_manager.cpp`) calls `NodeRuntime::accept_metadata_commit()` for
  every observed peer head on *every* call -- i.e. on essentially every
  ordinary metadata read cluster-wide, same as `accepted_heads()`. When a
  certificate's underlying record can't be materialized locally,
  `MetadataReplica::accept_commit()` rejects it via its own early
  materialize check -- a completely separate code path from
  `accepted_heads()`/`refresh_materialized_head_in_memory_locked()`, and
  therefore untouched by 0.26.1's cooldown. This produced the `ignoring
  metadata head without a valid acceptance certificate` WARN (also seen
  during the 0.26.1 incident, interleaved with the other one) on every call,
  unthrottled.
- Fix: the same 30-second per-hash cooldown pattern, applied to this path
  (`unacceptable_head_retry_at_`, `MetadataManager`): a hash recently
  confirmed unacceptable is skipped outright on subsequent calls -- no
  repeated peer-import RPCs, no repeated rejection warning -- until the
  cooldown expires.
- Testing gap, disclosed rather than papered over: unlike 0.26.1's fix, this
  one has no dedicated regression test. `read_group()` requires a real
  multi-node RPC harness to exercise (`discover_accepted_heads()` makes
  actual network calls), and building that harness wasn't done here. Full
  test suite passes unchanged; this fix is verified by code reading and the
  same live incident's log evidence, not by a new automated test.

## 0.26.1: Bound retry storms from an unreconstructable accepted metadata head (development)

Built and run from a working tree; no commit carries this number. Its code is in git with 0.27.0 (`1c686fc`).

Fixes a live 2026-09-06 incident found while stress-testing 0.26.0 with
deliberate concurrent multi-origin writes (movies from one node, TV from
another, into the same namespace at once): `node-e` and `node-c`
both fully stalled -- zero metadata mutations, zero object writes -- for
over 5 hours with no self-recovery, spinning `WARN media information
publication failed: ... accepted metadata head cannot be reconstructed` and
similar at 2-47 times/second.

- Root cause: `MetadataReplica::refresh_materialized_head_in_memory_locked()`
  and `MetadataReplica::accepted_heads()` both throw the instant any entry in
  the node's accepted-head set fails to reconstruct from local history, with
  no backoff. `accepted_heads()` alone is on the hottest path in the system
  -- called on essentially every metadata read, conflict reconciliation,
  catalogue publication, and checkpoint-maintenance tick -- so once one head
  became unreconstructable, every caller cluster-wide re-attempted and
  re-threw immediately, forever. The exact mechanism that made that one head
  unreconstructable was not conclusively pinned down (the likely trigger is
  a stalled `has_metadata_history_entry` RPC observed in the logs seconds
  before the stall began, interacting with peer history-import under the
  concurrent-write load) -- both known insertion paths into the accepted-head
  set (`store_commit`, `import_history`) were independently verified to
  already guard correctly against the specific chain-hole corruption that
  was the first suspect.
- Fix: both functions now rate-limit reconstruction attempts to once per 30
  seconds per hash. Within that window a still-broken head is treated as
  temporarily absent from the accepted set rather than a hard failure --
  callers that need exactly one head can converge on whichever other head is
  healthy, and ordinary reads keep serving the last good committed state
  instead of throwing on every call. This bounds the failure mode (one
  narrow reconstruction gap can no longer become an unbounded tight retry
  loop); it does not by itself explain or prevent whatever originally causes
  a head to become unreconstructable.
- Note for anyone who hits this: the fix only covers the runtime retry path.
  `MetadataReplica`'s constructor (`load_heads()`) re-validates every
  persisted accepted-head certificate at startup and is unaffected by this
  change -- a node restarted while still carrying the same broken head on
  disk will very likely fall into its existing recovery-seed fallback
  (quarantining the broken `history.log`/`heads.meta`, resuming from the
  last separately-cached committed snapshot in `recovery_required` mode)
  rather than simply resuming. `recovery_required` clears itself
  automatically on the first metadata read that completes by reconciling
  against a healthy peer (`MetadataManager::read_record_uncached()` calls
  `mark_recovered()` unconditionally on success) -- no manual repair step
  should be needed, but expect a one-time reset-and-resync, not a silent
  restart.
- Regression: `storage_metadata/test_unreconstructable_accepted_head_is_rate_limited_not_hammered`
  forces a real accepted head unreconstructable via a new test-only hook
  (`MetadataReplica::set_force_unreconstructable_for_tests`) and proves
  reconstruction is attempted once, not on every subsequent call.

## 0.26.0: Batch and cheapen DATA retention-check presence probes, fixing a serial-decrypt/RPC scaling cliff (development)

Built and run from a working tree; no commit carries this number. Its code is in git with 0.27.0 (`1c686fc`).

Fixes the live 2026-09-06 `node-e` incident: a bulk movie rsync froze
data publication for minutes, pinned the maintenance thread near 100% CPU,
and produced a hard control-RPC timeout against an unrelated peer. Root
cause, evidence and phased fix are in
`TODO/archive/2026-09-06-retention-check-batching-and-cheap-presence-plan.md`.

- `DistributedStore::retain_data()`'s per-extent candidate-presence scan --
  previously one `has_on()`/`have_object` round trip (a full local AES-GCM
  decrypt, or a synchronous network RPC) per (extent, candidate) pair, run
  serially on the thread that also drives metadata-publication acceptance --
  is now batched: candidates are grouped by node into a new `have_objects`
  wire message covering many extent IDs per request, and independent
  per-node batches run concurrently. Selection order and the
  `min_write_replicas` floor are unchanged; only the shape of how presence
  gets checked does. New `dht.retention_check_batch_size` (default 2000) and
  `dht.retention_check_concurrency` (default 8) config keys bound batch size
  and fan-out so an arbitrarily large publication cannot turn into an
  unbounded fan-out against one peer.
- `LocalStore::has()` -- already a cheap presence probe (an index lookup for
  packed objects, a single `stat()` for loose ones, never a decrypt) -- is
  now used for `has_on()`'s local candidate check instead of the
  full-decrypt `valid()`. It is also now `noexcept` and treats a zero-byte
  loose file as absent. This is safe specifically because the actual
  retention commit (`retain_on`/`retain_objects`) always re-verifies before
  persisting a claim; `rebalance_step`'s and `repair_step`'s presence checks
  have no equivalent downstream re-verification and deliberately stay on the
  full-decrypt path, so a corrupt replica still can't be counted as healthy
  placement.
- **Protocol addition:** `MessageType::have_objects`/`have_objects_reply`
  (wire values 40/118). An older peer mid-rollout answers it as an
  unrecognized message and the caller falls back to the pre-existing
  per-extent `have_object` path for that peer -- degraded speed during a
  rolling upgrade, not a correctness or availability issue.

## 0.25.0: Foundation for subsystem crash isolation: a mandatory thread guard, a shared macha_core, and a dlopen'd plugin loader (development)

Built and run from a working tree; no commit carries this number. Its code is in git with 0.27.0 (`1c686fc`).

Phase 0 of `TODO/archive/2026-09-05-subsystem-plugin-isolation-plan.md`, the design
response to 0.24.4's `node-e` crash-loop (an uncaught exception during
`FuseFrontend` construction took the entire node down, not just the FUSE
mount). Single binary, single process throughout -- no separate OS processes
or IPC. No subsystem has migrated onto the new interface yet (Torrent/FUSE
plugin migration is Phase 1/2); this release only lays the foundation.

- Added `run_supervised()`, the mandatory entry point for every
  subsystem-owned thread: it catches any exception (including non-`std::exception`
  throws) at the top of the thread body and logs instead of letting it
  escape. An exception escaping a `std::jthread`/`std::thread` lambda calls
  `std::terminate()` directly -- it never reaches any caller's `catch`, so
  this could not have been fixed by wrapping `main()` more carefully. Applied
  to all ~30 background thread/worker-pool construction sites across the
  codebase; a new regression test
  (`foundations/test_every_subsystem_thread_is_run_supervised`) scans every
  `src/*.cpp` and fails if a future thread construction bypasses it.
- `macha_core` is now a shared library (`libmacha_core`), not a static one,
  so it, the `macha` executable and every future subsystem plugin share
  exactly one copy of its classes and global/static state. Fixed the two
  link seams this broke (`make_libav_media_engine`,
  `apply_embedded_music_metadata`/`embedded_music_metadata_from_host`): the
  real FFmpeg-backed implementations now register themselves into
  `macha_core` at static-init time instead of being resolved as unresolved
  symbols by whichever executable links them, which only worked when
  `macha_core` was static. `media_engine_stub.cpp`/`media_metadata_stub.cpp`
  are removed -- their no-op behaviour is now `macha_core`'s own default
  when nothing registers a real implementation.
- Added the `Subsystem`/`SubsystemContext` interface and a versioned plugin
  ABI (`subsystem_abi.hpp`): a plugin exports one `macha_subsystem_entry()`
  symbol carrying a build-identity stamp (project version + git commit) that
  must match the running core's own before it is ever constructed -- a
  plugin built against a different core revision (a partial deploy) is
  refused at load time, not run with an incompatible ABI.
- Added `SubsystemSupervisor`: discovers `.so`/`.dylib` plugins in a
  configured directory, and keeps each one's construction/start attempt
  behind a backed-off retry loop that disables itself after too many
  failures in a window rather than crash-looping forever -- the general
  fix for the exact failure class that crash-looped `node-e`. Verified
  with real `dlopen`'d fault-injection plugins (`tests/plugins/`), not
  in-process mocks: a plugin whose `start()` always throws is retried,
  faulted and disabled without the test process itself going down; a
  plugin with a mismatched build identity is refused outright.
- Added `plugin_path` to `Config`/`config.yaml` (default: the directory
  containing the running executable), and a `subsystems` block to
  `GET /api/v1/status` reporting each loaded subsystem's name/state/restart
  count -- currently always empty, since nothing has migrated onto the
  interface yet.
- **Breaking config change:** top-level `mount_path` moved to
  `fuse.mount_path`, ahead of FUSE's own migration to this interface in a
  later phase. A top-level `mount_path` now fails startup with an explicit
  obsolete-key error instead of being silently ignored. Every deployed
  node's `macha.yaml` needs this key moved before upgrading.

## 0.24.4: Fix a crash-loop introduced by 0.24.3's namespace-skip escape hatch (development)

Built and run from a working tree; no commit carries this number. Its code is in git with 0.27.0 (`1c686fc`).

- Fixed a same-night regression in 0.24.3's `skip_blocked_namespace_operation()`:
  it journals a `namespace_done` marker for an operation that was
  deliberately abandoned without ever being published, but the durable
  journal's replay validator required every `namespace_done` to have a prior
  `namespace_published` record for that sequence -- a real invariant for the
  ordinary success path, but one the new operator-skip path never satisfies
  by design. The very next process restart replayed that record, threw
  `DecodeError("invalid FUSE namespace completion marker")`, and crashed;
  because the record is durable, every subsequent restart hit the same
  failure, crash-looping indefinitely. Surfaced live in production on
  `node-e` (49 restarts before diagnosis) after deploying 0.24.3.
  Fixed by no longer requiring `namespace_published` for `namespace_done`
  during recovery, since "abandoned without publishing" is now a legitimate
  terminal state alongside "confirmed published." Regression:
  `test_fuse_journal_replays_operator_skipped_op_without_a_published_marker`.

## 0.24.3: Fix ingest job resurrection, a metadata data race, and a wedged FUSE namespace queue (development)

- Fixed cleared ingest jobs resurrecting: seven sites in `src/ingest.cpp` read
  or wrote `jobs_[job.id]` via `operator[]`, which default-constructs a fresh
  `queued` job if an operator's `clear()` had already erased a terminal job
  while its worker was still inside `process_job()`/`plan_job()`/
  `copy_file()`/`import_job()` -- silently re-inserting a job the operator
  just removed. All seven now use `find()` and treat "already gone" the same
  as cancelled. Regression:
  `test_cleared_ingest_job_does_not_resurrect_while_worker_finishes`.
- Fixed a genuine data race on `LocalStore::last_mutation_generation_`:
  `scan()` wrote it outside `m_` while `durability_barrier()` read it under
  `m_`. The write now happens under the same lock.
- Fixed `MetadataReplica::accept_commit()` writing the full committed
  snapshot to the checkpoint file (`reset_checkpoint`, potentially hundreds
  of MB) while holding the replica's global mutex, on the metadata RPC path
  -- every other reader/writer needing only that mutex would queue up behind
  one slow fsync. The checkpoint write now happens after the mutex is
  released, serialized only against other durable-mutation writers, mirroring
  the same off-lock-write/on-lock-bookkeeping pattern `import_history()`
  already used for `write_history_frame`. Regression:
  `test_accept_commit_refreshes_checkpoint_on_both_repair_and_ordinary_paths`.
- Added an operator escape hatch for a FUSE namespace operation wedged on a
  non-retryable backend error: the publication worker previously retried the
  same operation forever on a 5s backoff with the entire queue blocked behind
  it, and no way to skip it. New `GET/POST
  /api/v1/manage/filesystem/blocked-namespace-operation[/skip]` routes (via
  new `FuseFrontend::blocked_namespace_operation()`/
  `skip_blocked_namespace_operation()`) let an operator who has independently
  confirmed it is safe explicitly abandon the exact stuck operation by
  sequence number, without falsely claiming its effect was achieved. This
  never happens automatically. Regression:
  `test_fuse_namespace_operator_skip_unwedges_a_non_retryable_backend_error`.
  Surfaced live during a `rm -rf` recovery on the production cluster; the
  actual root cause of that incident was operator error (an interrupted
  `rm -rf /mnt/machamedia`, recovered from ext4 backups), not a Macha bug.

## 0.24.2: Fix status() blocking on a contended subtitle-cache lock (development)

- Fixed `PlaybackManager::status()` taking each session's subtitle-cache
  mutex while still holding the global session mutex, and doing so with a
  blocking lock: a single slow WebVTT extraction on one session could stall
  `status()` and, transitively via the global mutex, every other playback
  operation (create/patch/delete/cleanup). The per-session subtitle-cache
  read now happens after the global mutex is released and is `try_lock`-only,
  so a busy session simply contributes a stale/zero count to that snapshot
  instead of blocking. Regression test:
  `test_status_does_not_block_on_a_contended_subtitle_cache`
  (`tests/test_media_playback.cpp`). Separately confirmed, on code review,
  that `public_stream_response` does not hold the global mutex across libav
  work as previously suspected -- see `TODO/ACTIVE.md` item 2.

## 0.24.1: Fix false-consensus metadata history compaction, add conflict-preserving manual repair (development)

- Fixed a real production incident: `NodeRuntime::accept_history_checkpoint_proposal()`
  acked a history-compaction floor proposal unconditionally, with no check that
  the acking replica had actually reached that floor itself. A lagging replica
  (offsite, higher latency) proposed compacting to its own stale floor; two
  already-more-advanced replicas both acked it anyway, manufacturing a false
  3/3 consensus. The lagging replica then compacted to that stale point,
  permanently discarding the only bridging history connecting it to the rest
  of the cluster's current state -- leaving every node with two accepted
  metadata heads and no common ancestor, and the catalogue fully unavailable
  cluster-wide. `MetadataReplica::record_checkpoint_ack()` now refuses to ack
  a floor unless it exactly matches the replica's own current single accepted
  head; `compact_history_if_safe()`'s own local safety check can no longer be
  fed a false premise by a peer.
- Added `plan_conflict_preserving_metadata_repair()` and three new
  `macha-metadata-repair` actions (`--plan-conflict-merge`,
  `--stage-conflict-merge`, `--accept-conflict-merge`) for the case the
  existing causal-dominance repair explicitly refuses: two heads with no
  common ancestor where neither strictly dominates the other (concurrent
  divergence). Reuses the existing three-way `merge_metadata_snapshots()`
  with a deliberately empty base -- every entry identical on both sides
  reconciles regardless of base, and any entry that actually differs becomes
  a durable first-class conflict (both alternatives preserved, nothing
  destroyed or silently chosen) exactly as ordinary reconciliation would
  record it. Refuses outright if either head has an entry the other lacks,
  since an empty base also disables the rename/move-collision detection a
  real common ancestor would drive.
- Added `macha-metadata-repair --diff-heads` to print exactly which
  namespace paths differ between two accepted heads, field by field, instead
  of only the aggregate counts the existing report prints.
- Used the above to recover the live 3-node cluster from the incident:
  restored 1545 of 1546 namespace entries immediately; the one entry that
  had genuinely diverged (a single in-progress ingest, one replica's copy a
  strict continuation of the other's) was preserved as an explicit conflict
  rather than guessed at. No media data was lost -- DATA extents are a
  separate storage class from the metadata/namespace layer this incident
  affected, and were confirmed untouched on disk throughout.

## 0.24.0: Cluster session/auth subsystem, replacing the old viewer-session headers (development)

- Added a real `/api/v1/session` REST resource: `POST` mints a bearer-token
  session (anonymous-only for now, empty credentials), `GET` introspects the
  caller's own session, `DELETE` revokes it. The minted token is now required
  as `Authorization: Bearer <token>` on every API call except the
  already-self-authenticating signed streaming/asset capability URLs. This
  closes a standing gap where auth was optional whenever `token_file` was
  unset -- there is no more "disabled" state; every non-exempt request now
  needs a live session.
- Sessions are small (id + roles + timestamps), cluster-replicated: a create
  or revoke is pushed synchronously to every reachable peer
  (`NodeRuntime::propagate_session`), with a periodic best-effort gossip
  backstop for anything a peer missed while unreachable, modelled on the
  existing `TelemetryStore` gossip shape rather than `Membership`'s
  tombstone-only pattern (sessions need real expiry and deletion). Each node
  holds its own full replica in memory, so a local bearer-token lookup is
  always O(1) with no network round trip -- there is no separate cache layer,
  a pushed mutation *is* the cache invalidation everywhere else. Persisted to
  local disk (best-effort, alongside the existing telemetry checkpoint) so a
  restarted node doesn't need every client to re-authenticate.
- Built with two extension seams for later work: a `CredentialValidator`
  interface (only an anonymous validator exists today; real credentials are a
  drop-in replacement) and a `session_has_role()` helper (not yet wired into
  any route -- per-route/action role gating is still a separate future step).
- Retired the ad hoc `Macha-Viewer-Session`/`X-Macha-Viewer-Session` headers
  and `viewer_session_id` body field: playback's "logical viewer" correlation
  (replacing an in-flight session instead of stacking a second stream) is now
  tied 1:1 to the authenticated session, which also closes a minor spoofing
  gap (the old idempotency fingerprint trusted an arbitrary client-supplied
  key). A client wanting several independent concurrent viewers now mints one
  anonymous session per viewer.
- Moved playback session creation's `Idempotency-Key` from a request header
  to an `idempotency_key` query parameter on `POST /api/v1/playback/sessions`.
  The response no longer echoes the key back, but still reports
  `X-Macha-Idempotency: created|replayed`, since that value carries real
  information the client can't otherwise infer.
- Fixed during joint live testing with the client: `SessionManager::create()`
  never actually checked `max_sessions` -- only `apply()` (the gossip-received
  path) did. A client bug (a proactive-refresh timer whose delay silently
  overflowed on a ~30-day TTL) caused a real re-mint storm against a live dev
  node; the server handled the load fine but would have grown its local
  session replica without bound had the storm run longer. `create()` now
  returns `std::nullopt` (surfaced as `429 too_many_sessions`) once the local
  cap is reached.

## 0.23.11: Snap transcode seeks to source keyframes, cutting seek startup cost (development)

- Live-measured a seek deep into a transcoded HEVC Main10 title costing
  ~7s to first fragment versus ~2s from position zero. Root cause: for
  transcode (unlike remux), a seek lands on the nearest source keyframe but
  then fully *decodes* (not just skips) every frame between that keyframe
  and the exact frame-accurate requested position, purely so encoding can
  start at that exact frame -- a viewer does not need that precision, and it
  can cost a full GOP's worth of software HEVC decode on slow hardware.
- Fixed by snapping the transcode seek itself to the nearest keyframe at or
  after the target (`media_vod::nearest_keyframe_at_or_after`), in both the
  cold-session-creation path and the interactive PATCH-seek fast path
  (`reseek_hls_vod`). Deliberately does not reuse remux's `indexed_plan`
  for this: that function also validates keyframe density across the
  *entire remaining file*, which is irrelevant to transcode (it lays down
  its own GOP structure regardless) and was observed to silently reject the
  snap -- with no error, just silently falling back to the old frame-accurate
  behaviour -- whenever any other part of a long file had a sparser GOP.
- Second bug caught only via live measurement showing no improvement despite
  correct-looking code: the keyframe's timestamp was rounded to milliseconds
  with `llround` (nearest), which can round a fractional-millisecond
  keyframe timestamp *down*; reconstructing microseconds from that
  truncated value then made the container seek land one keyframe *earlier*
  than intended -- a full extra GOP decoded for nothing. Fixed by rounding
  up (`ceil`) instead, everywhere a keyframe timestamp (not a raw user
  seek request) is converted to milliseconds.
- Verified live: ~7s reduced to ~4s for a fresh seek on quiet hardware
  (position zero remains ~2-2.5s). A residual ~1.7s gap versus position
  zero remains unexplained and is left for follow-up, rather than guessed
  at -- a stream-info/container-seek timing diagnostic was added
  (`media playback pipeline seek timing`) to help isolate it.
- Also fixes the interactive PATCH-seek case, though live measurement there
  was confounded by CPU contention between the old (still-encoding) and new
  pipeline during handover on constrained hardware -- a separate, likely
  larger effect for real-world scrubbing, not addressed here.

## 0.23.10: Fix seek/generation-replacement stall on stale segment requests (development)

- Live-diagnosed via a real seek into Orbiter 13 on a running node: a segment
  request against a superseded generation (e.g. client read-ahead, or a
  request already in flight when a seek arrives) could block for the full
  duration of the *replacement* pipeline's startup (`streaming.startup_timeout_ms`,
  15s default) before returning its 404. `update_session`'s seek path starts
  the replacement pipeline synchronously before stopping the old one (by
  design, to avoid a resource-accounting race -- see the ordering comment at
  the `stop_pipeline`/`start_pipeline` call site), and only `stop_pipeline(old)`
  wakes anything blocked in `MediaSegmentStore::wait_object()` on the old
  generation's store via `cancel()`. Nothing woke those waiters earlier.
- Fixed by adding `MediaSegmentStore::mark_superseded(bool)`, a lighter,
  reversible signal distinct from `cancel()`: it wakes `wait_object()` callers
  blocked on a not-yet-produced segment (so they get a prompt 404 `not_ready`)
  without stopping production or setting `finished`/`error`. `update_session`
  now marks the old generation's store superseded immediately, before
  attempting to start the replacement pipeline; if that attempt then fails,
  it is cleared again so the still-active old session keeps its normal
  long-poll behaviour. This does not change the existing resource-handover
  ordering/invariant at all -- `stop_pipeline(old)` still only runs once the
  replacement is confirmed.
- Added a regression test exercising `mark_superseded`'s wake and reversal
  behaviour directly against `MediaSegmentStore`.
- Not yet confirmed whether this was the cause of a separately reported live
  symptom (apparent ~1-2s A/V offset partway through a title) -- reproducing
  that report during investigation showed a seek triggering this exact stall
  cascading into the client's failover logic and losing playback position,
  but it was not established whether a real seek/PATCH occurred in that
  specific live report versus continuous playback simply outrunning
  real-time production. This fix addresses the confirmed stall either way;
  whether it resolves the original report remains to be observed live.

## 0.23.9: Fix audible pitch shift introduced by 0.23.8's drift correction (development)

- 0.23.8's `swr_set_compensation()`-based correction genuinely worked (bounded
  drift as measured), but the correction mechanism itself was wrong: nudging
  the resample ratio changes pitch, and no bound on that rate is small enough
  to be inaudible to a sensitive listener - reported live as an unacceptable,
  clearly audible pitch shift. That mechanism has been removed entirely
  (`maintain_audio_drift_compensation()`, `swr_set_compensation()`, and its
  supporting counters are gone).
- Replacement: enable libswresample's own built-in correction directly
  (`av_opt_set_double(swr, "async", 1, 0)` plus `swr_next_pts()` fed the real
  source PTS each frame) - the same machinery behind ffmpeg's own `-async 1`
  and the `aresample` filter's default behaviour. This corrects by injecting
  silence or dropping samples (`swr_inject_silence()`/`swr_drop_output()`),
  never by changing the resample ratio: `max_soft_comp` (the opt-in
  pitch-bending stretch/squeeze path) is left at its disabled default and is
  never touched by this code, so a pitch shift is structurally not possible
  through this path.
- This replacement had its own near-miss during development: an initial
  attempt tried to avoid overflowing `swr_next_pts()`'s required
  `AVRational{1, in_rate*out_rate}` denominator by dividing it by
  `gcd(in_rate, out_rate)` - but that unit is a unit fraction (numerator 1)
  and a unit fraction cannot be reduced by any GCD (`gcd(1, N)` is always 1).
  The result was silently ~48000x too coarse for the common 48kHz -> 48kHz
  case, which made libswresample believe it was catastrophically far ahead
  and drop nearly all audio (measured: 5 packets survived an 8-minute
  capture). Caught in local verification before reaching any node clients
  actually watch on. Fixed by rescaling into the safe `1/in_rate` unit first,
  then multiplying by `out_rate` as plain `int64_t` arithmetic - never
  constructing the overflow-prone `AVRational` at all, matching the pattern
  ffmpeg's own `libavfilter/af_aresample.c` uses.
- Re-verified against the same real title after the fix: audio packet count
  and duration are healthy across a full 8-minute capture (no dropped audio),
  and the audio/video offset still oscillates within roughly ±15ms instead of
  growing unbounded - same drift-correction quality as 0.23.8's measurement,
  now via a mechanism that cannot shift pitch.
- Same known gap as 0.23.8: no automated regression test yet for the real
  (non-stub) transcode audio path; both this fix and the incident it fixes
  were only caught by live measurement and live listening, not CI. Building
  that harness (Phase 0 of the resilience plan) would have caught both the
  pitch shift and the near-total-silence regression before either shipped.

## 0.23.8: Bounded audio drift compensation for transcoded playback (development)

- Transcoded audio's presentation clock (`StreamPipeline::audio_next_pts` in
  `src/media_engine.cpp`) was a free-running sample counter, seeded from the
  real source timestamp once at pipeline start and never re-anchored
  afterward - unlike video, which re-derives its PTS from the real source
  timestamp on every single frame. Any systematic mismatch between resampled
  output sample count and real elapsed source duration (resampler rounding,
  EAC3 frame timing, channel downmix) compounded without bound for the life
  of the stream. Measured live against a real title (EAC3 5.1 -> AAC stereo):
  ~0.4ms drift per second, extrapolating to hundreds of ms over a feature-length
  film - matches user reports of audible desync a few minutes into playback.
- Fix: `maintain_audio_drift_compensation()` periodically compares the
  running produced-sample count against the expected count derived from the
  current frame's real source PTS, and uses `swr_set_compensation()` to
  gradually nudge the resample ratio back toward the source timeline (bounded
  to roughly 1% speed adjustment per correction window) rather than either
  leaving the drift unbounded or snapping to a corrected PTS (which would
  produce an audible click).
- Verified against the same real title: offset now oscillates within roughly
  ±15ms across an 8-minute sample instead of growing monotonically, well
  under the threshold where A/V desync becomes perceptible.
- Known gap: no automated regression test exists yet for the real (non-stub)
  transcode audio path - `macha-tests` links a stub media engine
  (`src/media_metadata_stub.cpp`) for speed, and this fix is verified only by
  live measurement against production content, not a deterministic CI case.
  Building that harness is exactly the Phase 0 exit criterion already
  described in `TODO/archive/2026-09-03-playback-resilience-and-av-sync-plan.md`;
  tracked there rather than duplicated here.

## 0.23.7: Per-node advertised API address fixes any-node Direct Play failover (development)

Built and run from a working tree; no commit carries this number. Its code is in git with 0.23.8 (`87b876b`).

- `GET /api/v1/status` now reports `api_host`/`api_port` on every entry in
  `nodes[]`: where clients should reach that node's HTTP/catalogue API,
  distinct from the existing `host`/`port`, which is the node's internal RPC
  bind address and was never a reliable (or even necessarily correct-protocol)
  address for REST calls. Any-node Direct Play failover was guessing peer
  ports from the RPC bind address and landing on the wrong port; it now uses
  this field instead.
- New optional `catalogue.api.advertised_host` / `advertised_port` config
  covers NAT/port-forwarding, mirroring the existing `network.advertise`
  pattern for the RPC port. `advertised_host` defaults to this node's
  resolved RPC advertise address (not the bound `listen`, which is
  conventionally a wildcard bind and not itself dialable); `advertised_port`
  defaults to the bound `port`. Distinct from the existing self-only
  `connectivity.advertised` field, which covers this node's own
  external/UPnP RPC-port connectivity, not peers' API addresses.
- Carried over the existing gossip wire's trailing-optional-field pattern
  (`NodeTelemetry`) so nodes mid-rollout on the previous version keep
  interoperating; older peers simply don't report `api_host`/`api_port` yet.

## 0.23.6: Safe distributed checkpoint and metadata-history compaction (development)

- `MetadataReplica::compact_history_if_safe()` - an existing, tested local
  primitive that re-roots `history.log` at the sole committed accepted head -
  is now actually called in production, gated behind a new cluster-wide
  distributed checkpoint protocol. Previously it had zero callers: a
  generation-only safety check was known to be unsafe (a returning accepted
  branch could outlive the common ancestor on every replica), so history
  compaction stayed permanently disabled and `history.log` grew without
  bound.
- New leaderless propose → durable-ack → commit → prune round
  (`MetadataManager::attempt_history_checkpoint()`, new `propose_history_floor`
  / `commit_history_floor` RPCs, new durable `checkpoint-proof.meta` per
  replica). Compaction only fires once every durably-known participant has
  durably acknowledged the exact same accepted-head hash as the new ancestry
  floor - mirrors the existing `all_known_reachable()` gate already used for
  destructive object GC. A restart only ever trusts a proof that still
  validates against the replica's current committed head.
- A returning node whose own compaction floor has since been pruned
  everywhere else in the cluster (peers compacted further while it was
  unreachable) now converges automatically instead of getting stuck
  advertising an unmergeable rootless sibling forever.
- No client-visible behavior change. Existing nodes with multi-gigabyte
  `history.log` files (from the previously-unbounded retention) shrink back
  to a single root record once the cluster completes its first round.

## 0.23.5: Cluster-wide ingest/torrent job visibility and control (development)

- `GET /api/v1/ingest/jobs` and `GET /api/v1/torrents/jobs` (list and
  single-job) now answer with every job in the cluster, not just the jobs
  owned by the node the client happened to talk to. Each job is tagged with
  its owning `node_id`. Implemented as an on-demand RPC survey of active
  peers (new `get_ingest_jobs`/`get_torrent_jobs` wire messages), not
  replication - a peer that can't be reached is skipped, not fatal to the
  request.
- `POST .../jobs/{id}/{pause,resume,retry,cancel,clear}` now works
  regardless of which node's API receives the request: if the job isn't
  owned locally, the action is forwarded to the owning node via a new
  `ingest_job_action`/`torrent_job_action` RPC and the result (including the
  updated job, still tagged with its `node_id`) is returned as if it had
  been handled locally. The existing 404-vs-409 semantics (job not found vs.
  job can't perform that action in its current state) are preserved
  cluster-wide.
- No client-visible API surface changed beyond the new `node_id` field on
  each job - existing UIs keep working unmodified, just with complete
  visibility instead of a partial, node-dependent view.

## 0.23.4: Signed artwork capability URLs (development)

- Embed a signed, short-lived capability URL (`?exp=...&sig=...`, HMAC'd with
  the cluster auth key) directly on each artwork reference in catalogue
  responses (`GET /api/v1/catalogue/items`, `/items/{id}`, `/search`),
  alongside the existing bare `id`/`role`/`mime_type` fields. This lets a
  client load artwork via a plain `<img src>` without attaching a bearer
  header, the same way playback stream/subtitle URLs already carry their own
  embedded authorization rather than requiring a separate header. Unlike the
  session-scoped stream token, artwork has no session to anchor a validity
  window to, so the expiry is explicit and carried in the URL; default TTL is
  24h, configurable via `catalogue.api.artwork_capability_ttl_ms` - long
  enough that normal browsing/caching isn't disrupted, with an expired URL
  recovered by simply re-fetching the catalogue item. The existing
  header-authenticated `GET /api/v1/catalogue/artwork/{id}` endpoint is
  unchanged and still works with a bearer token; the signature is verified
  (not just the URL shape) before the request is ever exempted from that
  check, so an unsigned request to the same path still requires the ordinary
  bearer token when one is configured. Artwork responses also now carry
  `Cache-Control: public, max-age=<ttl>, immutable`, since the id is a
  content hash and the bytes it names never change.

## 0.23.3: HTTP keep-alive, honest Status telemetry, and metadata/startup reliability (development)

- Implement bounded HTTP/1.1 keep-alive for the catalogue/media API server
  instead of closing every connection: reused connections are bounded by
  configurable `keep_alive_max_requests` and `keep_alive_idle_timeout_ms`,
  yield early under accept-queue backlog so a busy or idle keep-alive
  connection cannot starve a waiting new connection, and always close rather
  than reuse when a request body was not fully drained from the wire.
- Stop presenting stale peer telemetry as current: `/api/v1/status` now
  treats a live sample older than the freshness window exactly as if no live
  sample existed for `storage`/`cache`/`runtime` figures (falling back to
  durable last-known data, or explicit unavailability), rather than showing
  arbitrarily old RSS/CPU/load/capacity numbers as authoritative merely
  because a sample was once observed.
- Add a truthful per-node `phase` (`starting`, `recovering`, `ready`) to
  telemetry so a node's own in-progress local recovery - which legitimately
  reports zero capacity/usage before its storage is ready - is no longer
  indistinguishable on the wire from a genuinely empty node. A recovering
  peer now reports `state: "online"` (control-plane reachable, which is
  true) with `phase: "recovering"` and non-authoritative storage/cache
  figures instead of fabricated-looking zero, and `cluster.conditions`
  reports "one or more online nodes are still recovering" for that window.
  This directly fixes the 0.23.1 rolling-deployment incident where Status
  reported all nodes green with plausible load figures while nodes were
  stopped or 80-100 seconds into recovery.
- Serialize foreground metadata-head reconciliation (`MetadataManager::read_group()`)
  behind a dedicated `reconciliation_mutex_`, re-checked after acquisition, so
  concurrent reads observing the same accepted-head divergence produce at
  most one merge commit instead of each independently publishing its own.
  Unlike the write/repair paths, ordinary reads previously took no lock at
  all here; under real operational churn (node restarts/reconnects) this let
  redundant, mostly `Body::full` reconciliation commits accumulate on every
  concurrent read during a divergence window, which is the direct cause of a
  live node's metadata history growing from 37MB to 20.9GB in under a week.
  The underlying divergence-tolerant merge/history-fetch machinery is
  unchanged; only concurrent access to the merge-and-publish step is now
  serialized.
- Bound `Service::wait_services_ready()`, which previously waited on local
  startup with no timeout at all: a rare (reproduced at roughly 1-in-30
  startups under stress) internal stall below the readiness/subsystem
  construction path - one that neither completes nor throws - could hang a
  node forever with no diagnostic and no way for the process supervisor to
  intervene, since systemd's `Restart=on-failure` only ever triggers once a
  process actually exits. Add configurable `service_startup_timeout_ms`
  (default 120000); on timeout, log the last-known per-subsystem readiness
  state and terminate the process outright rather than attempt an ordinary
  exception unwind, which would try to join a startup thread that may be
  permanently blocked and hang identically in `stop()`. Restart-driven
  recovery replay on the next boot is what actually resolves the stalled
  state. The root cause of the underlying rare stall itself - a suspected
  lock or lost wakeup somewhere in subsystem construction/start - was not
  pinned down and remains open; this bounds its worst-case impact rather than
  eliminating it.

## 0.23.1: bounded FUSE recovery failure (development)

- Stop terminal asynchronous publication failures from being immediately
  re-admitted as deferred work. A journal-restored inode whose accepted
  namespace path has disappeared now remains explicitly poisoned for recovery
  instead of consuming a worker and flooding logs indefinitely; unrelated FUSE
  paths and control traffic remain serviceable.
- Add a crash analogue covering durable spooled writes followed by accepted
  namespace removal, proving exactly one terminal attempt, scheduler quiescence,
  and continued access to unrelated files.

## 0.23.0: memory amplification and parallel decode (development)

- Add `runtime.glibc_arena_max` (default 4, range 1 to 64), applied before service or codec threads start, so short-lived transcode threads cannot grow retained glibc arenas.
- Add `streaming.video_decoder_threads` (default 2, range 1 to 16) to bound decoder threads per transformed video.

## 0.22.4: ownership, teardown and retained-memory work (development)

- Make a late hydration submission during stop a rejected result instead of an exception that aborted the process, and complete queued promises before join.
- Add retained-owner counters for FUSE operations, overlay ranges, publication snapshots, durability tickets and playback fragments to status.
- Add `fuse.max_pending_write_bytes` (default 32 MiB) to bound copied FUSE write payloads before they enter the spool.

## 0.22.2: metadata reconciliation recovery (development)

- Reject compact metadata deltas which cannot reproduce the exact immutable
  snapshot byte ordering, including reconciliation which canonicalises an
  append-ordered garbage/tombstone set.
- Give local metadata replicas the same single-shot full-record fallback as
  remote replicas when a compact body fails exact reconstruction, preventing a
  valid library from becoming permanently unavailable behind a failed merge.
- Make node identity-association reset admission asynchronous: the API returns
  `202` after its small local durable tombstone, while peer propagation and the
  cluster metadata audit execute off the request path.
- Retire reset identities from ordinary status listings, cluster health and
  capacity totals while preserving an explicit per-node `state: "retired"`
  audit response.

## 0.22.1: media information service and metadata repair tool (development)

- Add the media information service (`media_information.cpp`): session admission reads the immutable media profile from metadata and coalesces first-use inspection of the same file.
- Add the offline `macha-metadata-repair` tool for manual causal-merge repair of two accepted metadata heads.
- Add `docs/HA.md`, a three-node high-availability configuration guide.

## 0.22.0: media profiles during catalogue processing (development)

- Precompute each file's playback profile during catalogue hint processing and serve it at `GET /api/v1/catalogue/media/{media_id}/profile`.
- Make playback session creation idempotent under an `Idempotency-Key` header; a reused key with a different request is `409 idempotency_conflict`.
- Raise FUSE publication throughput: loader-class priority, resumable per-inode publication, within-file extent pipelining and pressure-aware spool retirement.

## 0.21.0: asynchronous node startup (development)

- Bring the RPC control plane and status API online before local backend recovery.
- Report startup/readiness independently from cluster reachability and storage availability.
- Make metadata-history cold-start linear and add periodic full-history anchors.
- Build UPnP support against miniupnpc API 18 headers which predate the symbolic
  `UPNP_GetValidIGD()` return-value macros, while preserving private-WAN and
  disconnected-gateway classification.
- Install Linux systemd units in systemd's unit search path rather than a
  Debian multiarch library directory, including migration of the old cached
  default and warning-free generated install scripts.
- Turn configurable FUSE spool capacity into event-driven write backpressure:
  pressure starts publication, admission progressively follows measured drain
  throughput, and saturation blocks writers rather than returning logical
  `ENOSPC`.

## 0.20.0: lifecycle, status and readiness

- Bring the RPC control plane and status API online before local backend recovery, and report readiness separately from cluster reachability and storage availability.
- Make metadata-history cold start linear and add periodic full-history anchors.
- These bullets were later relabelled 0.21.0 in the changelog and now open the 0.21.0 entry.

## 0.19.0: metadata replica availability

- Replace fixed metadata-voter placement with all-node metadata replication. Every active node is eligible to durably store namespace and catalogue-control metadata.
- Add `dht.metadata_min_write_replicas`: the literal number of distinct active metadata replicas which must durably store an immutable commit before it may be accepted. Legacy `dht.metadata_replicas` remains a migration-only alias and maps its old voter count to the equivalent former majority write floor.
- Replace the live metadata CAS/PREPARE/COMMIT state machine with immutable commit storage plus durable acceptance certificates. A replica stores a valid commit without comparing it to its current head; acceptance records the distinct durable store witnesses and survives their later absence.
- Persist a maximal accepted-head set on each replica. Independent partition branches coexist instead of competing for a single current slot; accepted ancestors fall out of the head set only when a descendant/merge commit supersedes them.
- Add protocol-20 `put_metadata_commit`, `accept_metadata_commit`, and accepted-head discovery RPCs; reject the legacy network CAS/PREPARE/COMMIT RPC family so live code cannot accidentally re-enter the old consensus model.
- Add encrypted compact metadata ancestry/history, exchange it between arbitrary replicas, collapse stale ancestor heads, and reconcile divergent accepted heads through deterministic two-parent merge commits. N simultaneous heads converge by repeated deterministic DAG merges rather than winner selection.
- Merge non-conflicting namespace changes automatically and preserve incompatible namespace/catalogue-root alternatives as durable first-class conflict records instead of silently choosing a winner.
- Invalidate metadata caches on an independent peer-observation epoch so same-generation sibling heads are discovered promptly; numeric generation alone is no longer a complete freshness signal.
- Let any active replica initiate virgin-cluster genesis. All virgin founders construct the same deterministic generation-2 root and publish it through the ordinary commit-store/acceptance path; there is no genesis coordinator, voter or PREPARE arbitration. Bootstrap-configured joiners remain fenced until their peer survey completes.
- Publish catalogue CONTROL objects against the same any-node metadata write floor and converge them opportunistically to active replicas.
- Fence catalogue CONTROL GC by catalogue-root epoch as well as object age: data-before-metadata staging survives the root epoch in which it is first observed/re-affirmed and cannot be reclaimed by a stale maintenance live-set during root publication.
- Replace metadata voter/quorum status with replica/write-floor fields while retaining deprecated 0.18 JSON aliases for client compatibility.
- Keep non-destructive DATA repair running from an accepted local branch while metadata reconciliation/validation is pending.
- Separate write availability from convergence validation: a reachable `metadata_min_write_replicas` cohort remains writable while reconciliation is pending, with validation reported independently as stability telemetry.
- Add durable causal DATA/CONTROL retention claims on physical copies. Metadata publication re-affirms referenced immutable objects before acceptance; local/remote deletion, placement eviction and GC refuse to remove a claimed copy. Missing claimed copies are repaired in bounded background slices even when the claiming branch is absent from the node's current namespace view.
- Keep GC useful during partitions: unclaimed staging/extra copies remain reclaimable, while inherited claims are released only after every currently known metadata replica is online and the accepted-head set is validated coherent. This prevents one partition from erasing an ancestor object still required by another accepted branch.
- Keep the 0.18 on-disk storage layout readable; bump the peer protocol to 20 because the metadata publication contract is intentionally incompatible with protocol 18/19.
- Fix protocol-20 compact metadata deltas so ordinary mutations retain SM12/SM13 write-floor and retention-governance state, persist completed retention baselines even with an empty migration roster, and preserve mutation-sequence counters across restart.
- Keep legacy accepted-head certificates readable during upgrade while preventing a protocol-20 branch from downgrading to legacy authority, and route background maintenance through the same virgin-cluster policy fencing as foreground discovery.
- Split dependency-free backend tests from concrete yaml-cpp/FFmpeg runtime-adapter tests so storage, cluster, filesystem, catalogue and playback policy coverage can build and run on constrained development hosts; add `run-tests.sh` to execute every test binary present in a build tree.

## 0.18.2: cluster status telemetry

- Add optional UPnP IGD public port mapping, AWS external-IP fallback, boot/manual public endpoint self-probing, runtime advertised endpoint updates, and Status API diagnostics.

- Add live node telemetry on the authenticated peer protocol, gossiped across the cluster with boot-incarnation sequencing, freshness expiry and rolling-upgrade compatibility.
- Persist a bounded coalesced last-known telemetry cache independently on each node; routine status persistence never mutates the namespace, enters metadata quorum/CAS, or replays historical telemetry. Legacy SM9/DLT3 status records remain readable for compatibility.
- Add durable SM10/DLT4 cluster-wide endpoint→NodeId reset tombstones under `/api/v1/manage`, including endpoint-, NodeId-, and IP-only scopes, live membership/telemetry/RPC eviction, stale-gossip suppression, propagation, confirmation metadata, and audit logging.
- Improve wrong-node RPC diagnostics with endpoint, expected NodeId, and the actually authenticated NodeId.
- Add `/api/v1/status` cluster/node status surfaces with authoritative live membership, explicit metadata availability (`unavailable`, `read-only`, `writable`), known-versus-online storage/cache totals, optional runtime/load/peer/RPC observations, and explicit connectivity re-check actions. Metadata availability is logged only on state transitions.
- Preserve maintenance dependency ordering while publishing metadata availability: when metadata repair cannot establish its required state, that maintenance pass stops before catalogue/GC/repair work rather than continuing against a failed metadata validation.
- Make authenticated metadata-journal replay reproduce the same deterministic same-generation sibling-seed arbitration accepted by the live replica, preventing valid replacement-node convergence state from failing restart with `seed generation conflict`.
- Fence catalogue CONTROL-store GC to the metadata generation used to build its reachability inventory, so a concurrent catalogue commit cannot have a newly-published manifest/shard deleted by a stale maintenance live-set (including with zero garbage grace).
- Protect the data-before-metadata catalogue publication window on every metadata voter: CONTROL GC will not reclaim objects written after that voter observed its current catalogue root, so newly staged manifests/shards survive until the successor root is committed and observed even when `garbage_grace` is zero.

## 0.18.1: acquisition recovery

- Add an explicit torrent retry action for completed downloads whose linked ingest job failed, reusing the existing persisted ingest job and staging payload without redownloading.
- Keep an operator-paused torrent paused until explicit resume instead of allowing a stale libtorrent status sample to overwrite the Macha job state.

## 0.18.0: storage correctness reset

0.18.0 defines a fresh on-disk/storage contract and intentionally does not migrate an existing Macha namespace.

- Separate authoritative DATA from priority CONTROL/METADATA storage.
- Rework DATA placement so configured capacity participates in stable deterministic placement and full/offline preferred owners use deterministic fallbacks.
- Define `min_write_replicas` as the synchronous DATA publication floor and `replicas` as the convergence target repaired in the background.
- Add node-local encrypted small-object packing with restart index reconstruction, torn-tail recovery, tombstones and copy-on-write compaction.
- Store catalogue structure as content-addressed shards plus a manifest in CONTROL storage; publish references only after metadata-voter quorum durability.
- Store artwork as ordinary DATA, using the same placement, fallback, replication, repair and GC rules as media extents.
- Add catalogue control-object convergence across current metadata voters and defer scanner work during infrastructure/quorum outages without consuming semantic failure attempts.
- Preserve physical filesystem headroom with per-DATA-backend `reserve_free` admission.
- Retain the metadata memory-amplification corrections: shared immutable record payloads, streaming record hashes, compact/in-place deltas and reduced transient RPC copies.
- Add configurable stale Macha FUSE mount recovery before service startup with `fuse.unmount_if_mounted`.
- Bump the incompatible cluster transport/storage contract to protocol 18.
- Replace migration-era documentation with the current storage, durability and recovery invariants.

## 0.17.0: memory leak fixes, zero copy

- Share immutable metadata-record payloads and hash records incrementally, so copying a record no longer duplicates the namespace.
- Apply ordinary filesystem, catalogue and garbage mutations as exact in-place deltas, and replace full garbage-index copies with compact sorted indexes.
- Bound full metadata checkpoint and seed fan-out to one remote payload in flight; further file-descriptor exhaustion fixes (`8090686`).

## 0.16.0: ticket-based durability

- Replace layered object barriers with one `DurabilityDomain` per filesystem (`st_dev`); publication waits on generation tickets and only the domain coordinator issues `syncfs()`.
- Group-commit replayable publication generations in a 500 ms window; bump the transport to v15.
- Move capacity accounting out of publication transactions (one DIRTY marker per session, one CLEAN checkpoint at teardown) and add `docs/durability.md`.

## 0.15.2: durability generations

- Replace boolean deferred-durability state with monotonic LocalStore and StoragePool generations, so a barrier records the exact cut it made durable.
- Qualify provisional replica acknowledgements and barrier RPCs by `(process epoch, generation)`; bump the transport to v14.
- Retire completed FUSE spools by immediate unlink after the journal completion marker.

## 0.15.1: fsync() rearchitecture

- Move spool-backed publication from per-extent `fsync()` to publication generations with one stable-storage barrier before the metadata commit.
- Treat the FUSE spool and operation journal as the publication write-ahead log, with per-chunk spool digests so corrupt dirty data abandons only that inode.
- Make the persistent block cache explicitly ephemeral: it issues no barriers.

## 0.15.0: unified test framework

- Replace the monolithic test runner with one self-registering `macha-tests` framework running process-isolated cases concurrently, and add `MACHA_TEST_COVERAGE`.
- Also carries untitled fixes made after 0.14.12: FUSE recovery and recovery startup, FUSE descriptor limits, node genesis on startup, CPU use on a non-authoritative cataloguer, zero-length files in the cataloguer and control-plane priority.

## 0.14.12: FUSE stability fixes

- Quarantine non-empty FUSE spool files with no journal attribution as `*.orphan.*` instead of aborting startup; journal-referenced missing or short spools stay fatal.
- Keep one `ReadHandle` per open readable descriptor, acknowledge FUSE writes with POSIX buffered semantics, and make `fsync()` wait for the distributed commit.
- Add `fuse.spool_path` and `fuse.operation_journal_path`.

## 0.14.11: metadata recovery

- Recover a complete-length but unauthenticated final metadata-journal frame as a torn append, and name the failing file and offset when replay fails.
- When the primary checkpoint or journal is unrecoverable, seed from the persistent metadata cache snapshot behind a `metadata/recovery.required` marker until a quorum read succeeds.
- Route checkpoint replacement through the fsync-and-rename primitive and check journal fsync and close failures.

## 0.14.10: merge hardening and architecture tests

- Detach an open dirty inode from a path replaced elsewhere, so it cannot publish stale writes into the replacement.
- Make replica-presence checks verify stored objects, so re-putting good bytes replaces a corrupt replica.
- Bound pre-authentication RPC handshakes (eight, five-second deadline), add `catalogue.api.client_io_timeout_ms`, and add one fsync-and-rename durable state-file primitive.

## 0.14.9: durable FUSE operation journal

- Add a durable FUSE operation journal (`fuse-spool/operations.log`): mutations are fsynced locally before FUSE acknowledges them, and startup rebuilds pending namespace and data state from it.
- Refuse pre-0.14.9 non-empty spools, which have no journal describing them.
- A `direct` playback mode request is an explicit override and no longer checks client capabilities (`8fac19f`).

## 0.14.8: session and write priority

- Classify write-handle traffic as interactive rather than playback foreground, and pause FUSE publication while playback is active.
- Reuse the prepared VOD plan for a seek that repeats unchanged preferences, and reserve two of eight DATA RPC slots for foreground requests.
- Also carries cataloguer and namespace discovery fixes, hash exchange instead of full namespace metadata in discovery, and a scrub schedule (untitled commits).

## 0.14.7: wait-state and signalling refactor

- Fix stop-token condition-variable waits that could swallow notifications; hydration, playback cleanup and torrent sampling wake on events.
- Includes the 0.14.6 work: FUSE namespace adoption is local and revision-based, idle workers block instead of polling, and FUSE cache TTLs rise to 1 s (500 ms negative).
- Clear Metadata queues only the released media for rematching, and scanner state survives restart.

## 0.14.5: event-driven FUSE

- Remove the FUSE namespace refresh timer; namespace operations adopt a newer decoded snapshot on demand, and `fuse.refresh_interval_ms` is removed.
- Remove the 10 ms shutdown polling thread.

## 0.14.4: FUSE interface optimisation

- Namespace refresh checks the metadata generation first and reuses the shared decoded snapshot.
- Catalogue hint consumption is event-driven instead of a 10 Hz scan.
- Lower default settled maintenance pressure: 1 s scheduler interval, 10% idle targets, 2% scrub share.

## 0.14.3: FUSE stability, test visibility

- Make catalogue provider budgeting fair per metadata hypothesis, with a persisted, restart-safe candidate cursor.
- Includes 0.14.1 and 0.14.2: FUSE mutations time out only while queued, transient publication failures are retried, and bootstrap genesis fails closed after an incomplete checkpoint survey.
- Log each test's start, result and duration, and raise the CTest timeout to 300 s.

## 0.14.0: catalogue rework

- Add a persistent, prioritised, coalescing catalogue hint queue (`state_path/catalogue/hints.json`) fed by discovery, mutations, rescans and ingest, with `GET /api/v1/catalogue/hints`.
- Ingest jobs stay `cataloguing` until their hints settle, then report match results.
- Replace post-copy source deletion with explicit `clear` semantics and `delete_*_source_on_*` cleanup settings.

## 0.13.2: ingest, torrent and libtorrent build fixes

- Add the ingest and torrent acquisition mechanism (`acquisition_api`, `ingest`, `torrent`).
- Includes 0.13.1: closing a read-only FUSE handle no longer publishes another handle's dirty writes, and publication drops to one worker under sustained mount activity.
- Fix libtorrent 2.1 builds and select CMake policy CMP0167.

## 0.13.0: asynchronous, scheduled FUSE

- Replace the synchronous FUSE adapter with a bounded inode-based `FuseFrontend`: callbacks do only local work, with per-class deadlines and bounded publication queues under `fuse:`.
- Stage writes in a local append-only spool published asynchronously; `fsync` means local spool durability.
- Add a mount-table watchdog, and route FFmpeg diagnostics through Macha's logger with `ffmpeg_log_level`.

## 0.12.3: metadata editing and artwork

- Add `DELETE /api/v1/catalogue/items/{id}/metadata` and keep manual edits stable against the scanner.
- Treat attached-picture streams as artwork rather than video, ingest embedded audio cover art, and reconcile artwork by role and object ID.

## 0.12.2: Discogs and TV matching

- Add Discogs as an optional fallback music metadata provider, with 60-second circuit breaking for MusicBrainz and Discogs.
- Treat a one-year premiere difference as weak evidence in TMDB TV matching, and require episode titles to corroborate.

## 0.12.1: music matching candidates

- Make bounded provider work fair across Movies, TV and Music with round-robin queues.
- Resolve music through separate embedded-tag, recording-first, tags-plus-path and path candidate generators, keeping album artist and track artist apart.

## 0.12.0: subtitles and heuristic catalogue matching

- Replace single-pass parsing with scored `MediaProbeCandidateGenerator` hypotheses and bounded provider fallback across them.
- Serve subtitles as lazy time-segmented WebVTT; a subtitle-only PATCH no longer restarts the A/V generation, and bitmap formats are not advertised.

## 0.11.0: non-primary node extent write

- Add `dht.min_write_replicas` (default 1) as the degraded durable floor for data writes.
- Hedge stalled remote extent PUTs onto fallback owners after `dht.write_stall_ms` (default 2500).

## 0.10.4: catalogue cache invalidation

- Make catalogue API reads generation-aware: warm reads are served from a shared immutable snapshot, and the control plane refreshes it single-flight.
- Add `known_metadata_generation` to `/api/v1/catalogue/status`.

## 0.10.3: music catalogue scan rework

- Give each movie, TV and music provider its own roots (`providers.movies`, `providers.tv`, `providers.music`); the scanner-wide `roots` is removed.
- Read embedded audio tags first, with conservative filename fallback and MusicBrainz recording lookup.

## 0.10.2: Unicode paths and provider bounding

- Fix macOS Unicode path identity: NFD directory entries, aliases resolved to the stored spelling, existing keys unchanged.
- Negative-cache provider misses, fix TMDB TV-search caching, and bound enrichment with `catalogue.scanner.max_provider_requests_per_scan`.

## 0.10.1: FUSE caching and shutdown

- Replace zero-duration FUSE entry, attribute and negative caches with configurable 250/250/100 ms defaults.
- Make shutdown two-phase: signal every worker before joining, cancel mounted reads and writes, and stop RPC before joining maintenance.

## 0.10.0: garbage collection

- Replace tombstone-only reclamation with bounded local reachability GC after `maintenance.garbage_grace_ms`.
- Make garbage tombstones finite (SM8/DLT2) and bump the transport to v13.

## 0.9.4: put() fallback on peer failure

- Send a write to the fallback owner at once when a preferred owner's `put_object` cannot launch, instead of stalling the quorum.
- Allow partial catalogue scans when roots are absent, and add `catalogue.scanner.rescan_debounce_ms` and `rescan_max_delay_ms`.
- Remove the temporary rsync-stall instrumentation.

## 0.9.3: catalogue root transfer

- Move catalogue-root transfer to a metadata-object RPC on the CONTROL connection, and stop catalogue readiness waiting for all artwork.
- Bump the transport to v12.

## 0.9.2: catalogue TMDB matching

- Canonicalise Arabic, Roman and spelled-out numbers when scoring provider titles.
- Include the parsed identity in `no provider match` debug messages.

## 0.9.1: client stream info and catalogue scan

- Playback session responses report resolved mode, selected streams, source and output separately, and advertise only choices that negotiate.
- Rescan the catalogue after namespace content changes, debounced by `catalogue.scanner.mutation_debounce_ms`, and harden movie and TV path parsing.

## 0.9.0: metadata journalling

- Replace whole-snapshot metadata mutation with delta CAS, verified by every voter.
- Replace per-mutation snapshot rewrites with an encrypted append-only metadata journal and idle checkpoint compaction; 0.8.x state migrates on first start.
- Bump the transport to v11.

## 0.8.7: append to extent

- Append and resume writes extend the file extent by extent instead of rematerialising the whole file; overwrites reuse unchanged extents.
- Mounted writes can be cancelled, so SIGINT and SIGTERM do not hang behind a blocked FUSE write.

## 0.8.6: cache locking fixes

- Remove the persistent block cache's read/write lock convoy and the full cache enumeration on every insert.
- Serve catalogue reads from the synchronised snapshot, and fix a snapshot race that returned `EIO` to FUSE.

## 0.8.5: write performance and DEBUG noise

- Make foreground metadata mutation optimistic, with compact commit acknowledgements and compact successful CAS replies.
- Move broad timing telemetry from DEBUG to ALL.
- Bump the transport to v10 (0.8.5 was first committed as v9).

## 0.8.4: getattr/readdir and mounted-op priority

- Rank traffic as playback `foreground`, mounted I/O and read-ahead `read_ahead`, and maintenance `speculative`; move maintenance probes to the DATA lane.
- Serve `getattr` and `readdir` from a generation-cached decoded snapshot, and restore LocalStore accounting from a checksummed journal at restart.
- Report `server_version` in catalogue and playback status.

## 0.8.3: GC behaviour rework

- Stop rebuilding the full live/garbage inventory every five seconds: cache it per metadata generation and back off when settled.
- Replace repair's full-store listing with bounded cursors, and move hot-path logs from DEBUG to ALL.

## 0.8.2: seek behaviour

- A seek-only session PATCH reuses the prepared VOD plan instead of re-probing the source.
- Preserve the source sample aspect ratio through remux and transcode.
- The tag `0.8.2` is on `559b2f1`, the 0.18.2 commit, whose subject has the typo; 0.8.2 itself is `cf0143a`, untagged.

## 0.8.1: VOD playlist fixes

- Includes 0.8.0: transformed playback is a complete immutable HLS VOD manifest with keyframe-planned segments.
- Fix Matroska/WebM startup with a partially populated index, and reject remux plans whose index is too sparse.

## 0.7.3: mutex lock fixes

- Includes 0.7.2: `StoragePool` runs disk operations outside backend mutexes, RPCs no longer refresh storage usage, and scrub and rebalance use bounded persistent cursors.
- Remove the unused `DistributedStore::scrub_offset_`, fixing Clang `-Werror` builds.

## 0.7.1: back to two lanes

- Split peer transport into a CONTROL lane and a lazily opened DATA lane; bump the transport to v8.
- Make LocalStore capacity accounting asynchronous, so a large store no longer delays startup.

## 0.7.0: streaming player, FFmpeg integration

- Add negotiated playback sessions: direct play, fragmented-MP4 HLS remux and transcoding through an in-process libav media engine.
- Add capability-scoped stream URLs, a concurrent HTTP server with byte ranges, playback admission limits and `seek_ms` on session creation.
- Move operational documentation from `README.md` into `docs/`.

## 0.6.2: placement weights

- Replace equal-node extent placement with a stable capacity-weighted 2^32 shard space that keeps failure-domain diversity; bump the transport to v7.
- Add a per-node metadata mutation sequence clock (snapshot format 7), fixing the two-voter `EEXIST` race.

## 0.6.1: TMDB integration provider

- Add automatic catalogue scanning for movies, TV and music with TMDB and MusicBrainz providers and artwork download.
- Make the lowest active node ID the scanner coordinator.

## 0.6.0: single TCP connection mux, catalogue API

- Collapse peer lanes into one authenticated connection per peer with prioritised, pre-emptive variable-length frames; bump the transport to v6.
- Includes 0.5.0 to 0.5.2: a distributed media catalogue with an HTTP/JSON API, a priority cache hydrator with catalogue prediction, and a load-aware replica selector.

## 0.4.0: renamed to Macha

- Initial import into this repository: renamed to Macha throughout, transport v4 (`MCH4`), with no compatibility with pre-Macha nodes or state.
- Fix metadata genesis for symmetric bootstrap and more than one voter; replica counts can change by coordinated whole-cluster restart.
