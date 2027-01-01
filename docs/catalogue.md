# Catalogue

## Authority

The catalogue is cluster metadata. The scanner and the metadata editor produce media descriptions; the committed catalogue is a set of content-addressed CONTROL objects in the Dagda control store, reached from the namespace metadata's `catalogue_root`.

External providers are enrichment inputs, not recovery authorities.

## Structure

The catalogue is split into 64 shards. An item's id determines its shard. A manifest holds the optional `ObjectId` of each shard and the cluster's sort `articles`.

```text
namespace metadata
      |
      v
catalogue manifest (CONTROL)
      |
      +--> shard 00 (CONTROL)
      +--> shard 01 (CONTROL)
      ...
      +--> shard 63 (CONTROL)

catalogue item
      |
      +--> media IDs / metadata
      `--> artwork ObjectIds (DATA)

immutable media ID
      `--> validated playback profile (format, duration, bitrate and streams)
```

A mutation rewrites only the shards it changes, and the manifest.

## Immutable media profiles

A media-information worker on each node keeps its own persisted queue of
requests (from ingest, the scanner and the profile API; `requested` before
`background`). It deduplicates them, probes with speculative reads, and
stores the result against the content-derived `macha:` identity, not a
path. It yields to playback, and does no work while its queue is empty.

Playback uses a valid stored profile without media-object reads. If one is
missing, profile generation remains an optimisation rather than an admission
prerequisite: normal media negotiation continues through the configured media
engine. That viewer-required inspection takes over any speculative scan for the
same immutable media, concurrent callers share the flight, and success is
published asynchronously for future sessions.

Clients can read the validated profile without opening the media:

```text
GET /api/v1/catalogue/media/{url-encoded-macha-media-id}/profile
```

The response contains `schema_version` (3), `media_id`, `format`,
`size` (the file's bytes), `duration_ms`, aggregate `bitrate`, and per stream
`index`, `type`, `codec`, `profile`, `language`, `width`, `height`,
`channels`, `sample_rate`, `bit_depth`, `level`, `color_transfer`,
`dolby_vision_profile`, `dolby_vision_compatibility`, `default`, `forced`,
`bitrate` and `attached_picture`. Every stream field is present, with `0` or
`""` for a fact the stream does not have. It is served `private, immutable` and the media ID as its `ETag`: a media ID names its bytes, so
none of this changes. `size` is `null` when this node cannot find the file,
and that answer is served `private, no-cache`. `format` is libav's name for what the
file is; the playback `container`, which can depend on the file's name, is on
session facts only.

A client playing a file directly (Direct Play) can turn the byte ranges it
holds into times with the file's keyframe byte index:

```text
GET /api/v1/catalogue/media/{url-encoded-macha-media-id}/keyframes
```

```json
{"status": "ok", "schema_version": 1, "media_id": "macha:...",
 "container": "mp4", "offsets": "sample",
 "size_bytes": 1425529460, "duration_ms": 6443500,
 "streams": [
   {"index": 0, "type": "video", "codec": "hevc", "entries": [[0, 48], [2002, 1043377]]},
   {"index": 1, "type": "audio", "codec": "aac", "entries": [[0, 1040]]}]}
```

Each entry is `[time_ms, byte_offset]`, from the container's own index:
video keyframes, and audio samples at most one per second of media. A
stream's `index` is its container stream index: the same number as
`source.streams[].index` and `selected.video_stream` / `selected.audio_stream`
on a playback session, so a client can keep only the streams it is playing.
Times are the index's decode times (DTS), not presentation times: for video
with B-frames a keyframe's time is early by its composition offset, typically
tens to a few hundred milliseconds, so they place bytes but are not
frame-exact. Each
stream's entries are sorted by byte offset (times are not guaranteed to rise
in that order across an interleave). `offsets` says what an offset points
at: `sample` (MP4: the sample's exact position) or `cluster` (Matroska: the
Cluster holding the entry, at or just before it). Between entries the mapping
is the client's to interpolate; past the last entry the file ends at
(`duration_ms`, `size_bytes`). A Matroska file often cues only its video, so
its audio list may hold one entry or none.

The index is built once per media id: after the media's background profile,
or on the first request when that did not build it. It is stored as an
immutable DATA object referenced from the catalogue, like artwork, and is
never built on the playback path. The response is `immutable` with the
media id as its `ETag`. Codes: `400 bad_media_id`, `404 not_found` (this node
cannot find the file), `422 keyframes_not_supported` (a container that keeps
no byte index: only MP4 and Matroska do), `422 keyframes_failed` (the file
could not be read; `reason` says why, as for a profile failure). One index is
built at a time on a node.

Pre-session availability is guaranteed for a `macha:` identity, so a miss is
not normally a deferral. The order is:

| condition | response |
|---|---|
| not a `macha:` identity | `400 bad_media_id` |
| a book's file | `422 profile_not_applicable` with `kind: "book"` |
| a stored profile exists | `200` |
| no stored profile | probed there and then on the foreground path a session uses, stored, `200` |
| no stored profile, and this node has no media engine (streaming off) | `404 media_engine_unavailable`: not here; another node may have an engine or the profile |
| the probe failed | `422 profile_failed`, with `reason` when the engine said why (`source_unreadable`, `source_unsupported`, `source_read_timed_out`) |
| the media is not resolvable on this node | `202` with `{"status": "pending", "media_id"}`, `Retry-After: 1` and `Location` if background profiling was accepted, otherwise `404 not_found` |

The `202` is a residual fallback rather than the ordinary miss path. It is
advisory in either case: it does not prevent a client from starting normal
playback negotiation immediately.

## Skip segments

The stretches of a media a viewer may skip: data only, each client presents
its own skip button.

```text
GET /api/v1/catalogue/media/{url-encoded-macha-media-id}/segments
```

```json
{"status": "ok", "media_id": "macha:...", "segments": [
  {"kind": "intro",   "start_ms": 61000,   "end_ms": 151000,  "source": "chapter"},
  {"kind": "credits", "start_ms": 1440000, "end_ms": 1500000, "source": "chapter"}]}
```

`kind` is `intro`, `recap`, `credits` or `preview`; `credits` also marks where
an "up next" prompt may show. `source` says where a segment came from:
`chapter`, the container's chapters, read with the profile. A chapter names a
segment when its title is one, from its first word with at most a qualifier
after (`Intro`, `Opening Credits`, `Recap`, `Previously on ...`, `End
Credits`, `Ending 2`, `Outro`, `Preview`, `Next Time ...`; `OP` and `ED` as the
whole title), in any case; adjacent chapters of one kind join. Segments are in
start order. A media with none answers an empty list. Media the route cannot
place answers exactly as the profile route does (the table above), with
`422 segments_not_applicable` for a book. The answer is served `no-cache`.

## Commit protocol

A catalogue mutation starts from this node's own installed head and asks no peer. It uses optimistic concurrency:

- the expected root and the namespace signature must be unchanged, otherwise the commit fails as a conflict;
- new artwork references are proven present in the Dagda object store (or read as DATA);
- changed shards and the successor manifest are written to this node's Dagda control store;
- the namespace metadata is updated from the expected root to the new one, and objects the new root no longer references are retired.

An absent peer never blocks a catalogue edit. A node without a usable namespace view reports the catalogue unavailable, and scanner work defers without spending provider attempts.

## Control convergence

Holding the objects locally is enough to commit. The maintenance pass then ensures the current manifest and every shard it names are local, and offers them to every active node. An incomplete offer is retried after 5 s, and until it completes `GET /api/v1/catalogue/status` reports `error_code: "converging"`.

Two nodes committing from the same head produce conflicting roots. Each maintenance pass reconciles at most one: a three-way merge against their common ancestor. Edits to different items merge; edits to the same item, or to a parent and its child, stay as a recorded conflict and the roots they name stay live. The merged head is installed and converged as above.

## Artwork

Artwork is DATA, not CONTROL: content-addressed bytes written to this node's Dagda object store, whose own placement and replication keep it. A scanner batch waits for its artwork to be durable before it commits; if that cannot be confirmed, the batch's hints defer with `artwork_durability_unavailable`. Artwork is served by object id from any node that can read it.

The catalogue item records role, MIME type and `ObjectId`.

## Scanner hints

Each node keeps its own persisted queue of path hints and works only its own. Hints come from ingest (priority 100), a manual rescan (80), a namespace change (50) and the periodic scan (10); a namespace change is debounced (`catalogue.scanner.rescan_debounce_ms`, at most `rescan_max_delay_ms`). Only the coordinator, the active node with the lowest id, runs the scheduled discovery passes; any node runs a manual rescan.

Hints are processed in batches of up to 32 against one namespace snapshot, within `max_provider_requests_per_scan` provider requests; past the budget the scanner pauses `provider_batch_delay_ms`. A hint tries at most 5 candidates, one per turn, and `candidate_cursor` records where it is. Prepared matches are committed together, not one catalogue commit per file.

Failures are classified:

- provider and content failures count against the hint's attempts (at most 5);
- a catalogue conflict defers for 500 ms;
- an unavailable catalogue, namespace, provider or DATA store defers without counting.

A hint created after the batch's snapshot may name a file the snapshot lacks; it is deferred with `path_not_yet_visible`, not failed with `path_missing`. Clearing the ingest job that raised a hint removes only that origin: a `failed` hint stays, as the record that its file was never catalogued.

`GET /api/v1/catalogue/hints` lists this node's scanner hints, under `hints`, paged by `id` as every list is ([API conventions](api.md#lists)). Each has `id`, `path`, `priority`, `state` (`queued`, `processing`, `deferred`, `catalogued`, `no_match`, `failed`), `attempts`, `failures`, `candidate_cursor`, `ready_after_unix_ms`, `provider`, `media_id`, `catalogue_item_ids`, `origins` (`source`, `source_ref`, `priority`), `created_unix_ms`, `updated_unix_ms`, `result`, `error_code` and `error`.

`result` is `outside_catalogue_roots`, `ignored_term`, `not_media_file`, `no_media_candidate`, `unmatched_by_operator`, `matched <generator>`, `already catalogued`, or `null`. `error_code` is `path_missing`, `path_not_yet_visible`, `content_not_committed`, `provider_budget_exhausted`, `provider_unavailable`, `provider_error`, `catalogue_conflict`, `catalogue_unavailable`, `catalogue_error` or `artwork_durability_unavailable`. The `error` text is for people; act on the codes.

## HTTP routes

Reads need `media_viewer`; every mutation needs `manager`.

Errors on the `/api/v1/catalogue` routes carry the code as the string `error`, with `message` beside it and any further fields (`reason`, `parent_id`, `kind`, `parent_kind`) at the top level: `{"status": "error", "error": "bad_item", "message": "..."}`. A stale commit is `409 conflict`; any other unexpected failure is `503 catalogue_unavailable`. The two file routes below (Clear Metadata and unmatch) are answered by the management API and use its envelope, `{"status": "<code>", "error": {"code", "message"}}`.

Every item returned carries `availability` (`complete`, `partial`, `unavailable` or `unknown`) and, for a set, `availability_members`: how much of it the reachable cluster holds, as described in [Files and availability](files.md#catalogue-items). They are not part of the item: a `PUT` or `PATCH` body that names them is ignored there.

- `GET /api/v1/catalogue/status` - `server_version`, `enabled`, `ready`, `metadata_generation`, `known_metadata_generation`, `root`, `items`, `artwork_objects`, `local_artwork_objects`, `last_sync_unix_ms`, and `error_code` (`converging`, `unavailable`) beside `error`.
- `GET /api/v1/catalogue/items` - a sorted, filtered and counted list, or items by `ids`: [Catalogue lists](api.md#catalogue-lists).
- `GET /api/v1/catalogue/shards` and `GET /api/v1/catalogue/shards/{id}` - the whole catalogue in 64 parts, for a client that keeps a copy: [Catalogue change feed](api.md#catalogue-change-feed).
- `GET /api/v1/catalogue/search?q=...` - `{"total", "items": [...], "next_cursor"}`, best match first, paged as every list is ([API conventions](api.md#lists)); `total` counts every match, `limit` defaults to 50, and a search without `q` is `400 missing_query`. Case, accents, punctuation and a leading article do not count. Search also takes `kind`, which may repeat (`kind=movie&kind=show`; `movie`, `show`, `season`, `episode`, `artist`, `album`, `track`, `book`, `author`, `series`), and `parent`, which keeps only that item's children; both filter before `limit`, and an unknown kind is `400 bad_kind`. `author=<id>` and `series=<id>` keep only the books naming that author or series.
- `GET|PUT|PATCH|DELETE /api/v1/catalogue/items/{id}` - the item carries its revision as `ETag: "rev-N"`; `PUT`, `PATCH` and `DELETE` honour `If-Match` with that value and answer a stale one with `409 conflict`. `PUT` answers `201` for a new item and `200` otherwise; `DELETE` answers `204`, or `404 not_found`.
  - `PUT` replaces the item's descriptive fields; `media_ids` and `artwork` change only when the body names them, so an edit that leaves them out keeps the item's files and artwork. `PATCH` changes only the fields present, and `null` clears an optional one; a `PATCH` that renames an item also updates its `sort_title` unless a sort title was chosen. An unknown item is `404 not_found`.
  - A `parent_id` must name an existing item of the right kind (season under show, episode under season, album under artist, track under album; movie, show, artist, book, author and series take none): otherwise `400 parent_not_found` with `parent_id`, or `400 bad_parent_kind` with `kind` and `parent_kind`. A body that is not a usable item is `400 bad_item`.
  - A book's `author_ids` and `series` must name existing authors and series: otherwise `400 reference_not_found` with `reference_id`, or `400 bad_reference_kind` with `reference_id`, `kind` and `reference_kind`. Only a book carries them.
  - An edit locks the item against the scanner (`external_ids.macha_metadata_locked`) unless the body says `"lock": false`, which removes the lock.
- `DELETE /api/v1/catalogue/items/{id}/metadata` - Clear Metadata: removes the item and everything beneath it, and puts every file with their content in the unmatched list as it is (`GET /api/v1/manage/unmatched`), to be identified by hand. No provider is asked, so a bad match is not made again. Answers `204`; `404 not_found`, `409 catalogue_conflict` (`If-Match`).
- `DELETE /api/v1/catalogue/items/{id}/media/{media_id}` - unmatches one file from the item: the binding goes, and every file with that content is put in the unmatched list as it is (`GET /api/v1/manage/unmatched`), to be identified by hand; no provider is asked, and a scan does not reopen it. An item left with no media is removed, with each item above it left with no children, whoever made it. Answers `{"status": "unmatched", "item", "removed_item_ids"}`, without `item` when it was removed. Codes: `404 not_found`, `404 media_not_bound`, `409 catalogue_conflict` (`If-Match`).
- `POST /api/v1/catalogue/items/{id}/artwork?role=...&mime=...` - stores the body as artwork (DATA, above) and answers `201` with `role`, `id`, `mime_type` and the item's new `ETag`; without `role` or `mime` it is `400 bad_artwork`.
- `GET /api/v1/catalogue/artwork/{object id}` - artwork bytes. Each artwork entry on an item carries `role`, `id`, `mime_type` and a signed `url` (`?exp=...&sig=...`) that needs no bearer token and stays byte-identical inside a bucket of `catalogue.api.artwork_capability_ttl_ms` (default 30 days), so a browser cache keeps it; an expired URL is recovered by fetching the item again. The response is `public, max-age=<the TTL>, immutable` with the object id as its `ETag` (`304` on `If-None-Match`); a malformed id is `400 bad_id`.
- `GET /api/v1/catalogue/media/{id}/profile`, `/segments` and `/keyframes` - above.
- `GET|HEAD /api/v1/catalogue/media/{id}/content` and `.../conversions/{format}` - the file's bytes and its conversions, below.
- `GET /api/v1/catalogue/hints` - above.

## Books

Books are a class beside films, TV and music, with three kinds: `book`,
`author` and `series`. None has a parent. A book names its authors and its
series by reference, since it may have several of each (two authors; a
series that changes author; one book in a main series and a sub-series):

| field on a `book` | meaning |
|---|---|
| `author_ids` | the authors in credited order |
| `series` | `[{"series_id", "index"}]`; `index` is the book's position, `null` when unknown, fractional for a novella between two numbered books |
| `language`, `publisher`, `published` | from the file or the provider; `published` is the date as given |

Every item carries the five fields, empty or `null` for other kinds. The
ISBN is `external_ids.isbn13`; Open Library's ids are
`external_ids.openlibrary_edition`, `openlibrary_work` and, on an author,
`openlibrary_author`. A book's `media_ids` are its formats: an EPUB and a
PDF of one edition are one item with two files.

Authors and series carry title, sort title, synopsis, artwork and external
ids, never files. The scanner's ids come from the normalised name
(`author:tessa-pembrooke`, `series:fenmoor`), so files scanned on any node
meet at the same item, and a book's id from its ISBN (`book:isbn:<isbn13>`)
or its title and first author. An author or series left referenced by no
book goes with its last book unless it was edited, as an album does.
Clearing an author's or a series' metadata removes its books with it.
Without artwork of its own, an author or series shows a book's: the first
in the series, else the first by sort title.

A book's file has no playback profile:
`GET /api/v1/catalogue/media/{id}/profile` answers
`422 profile_not_applicable` with `kind: "book"`, and it is read through its
content, not a playback session.

### Content

```text
GET /api/v1/catalogue/media/{url-encoded-macha-media-id}/content
GET /api/v1/catalogue/media/{url-encoded-macha-media-id}/content?download=1
```

The file as it is stored, for any media id, not only a book's. `Range` is
honoured as RFC 9110 has it (`Accept-Ranges: bytes`; one range is `206`
with `Content-Range`; several are `206 multipart/byteranges`, in ascending
order with overlapping and adjacent ranges merged; a header in another unit,
malformed, or naming more than 64 ranges is ignored and the whole file is
`200`), the type comes from the file's name
(`application/epub+zip`, `application/pdf`, `application/x-mobipocket-ebook`,
`application/vnd.amazon.ebook`, `application/x-fictionbook+xml`,
`application/vnd.comicbook+zip`; a video or audio file its container's
type; otherwise `application/octet-stream`), and the response is
`private, immutable` with the media id as its `ETag`, since a media id names
its bytes. `download=1` adds `Content-Disposition: attachment` with the
file's name. The read is viewer work and streams; nothing is staged.
Codes: `400 bad_media_id`, `404 not_found` (this node cannot read the file;
the item's availability says where else), `416 bad_range` (a valid range set
none of whose ranges lies in the file).

### Conversion

A MOBI or AZW3 book's file as EPUB, made on request on the node asked, with
libmobi's `mobitool` (see `books.conversion` in the
[configuration](configuration.md#books)). The one format is `epub`; the
sources are `.mobi`, `.azw3`, `.azw` and `.prc` files.

```text
PUT    /api/v1/catalogue/media/{media-id}/conversions/{format}           start, or find ready
GET    /api/v1/catalogue/media/{media-id}/conversions/{format}           its state
GET    /api/v1/catalogue/media/{media-id}/conversions/{format}/content   the converted file
DELETE /api/v1/catalogue/media/{media-id}/conversions/{format}           drop it
```

A conversion is `{"status", "media_id", "format", "size", "mime_type",
"error_code"}`: `status` is `converting`, `ready` or `failed`; `size` is the
converted file's bytes when ready, else `null`; `error_code` says why it
failed (`unsupported_source`, `encrypted`, `conversion_failed`,
`conversion_timed_out`, `source_unreadable`, `source_too_large`), else
`null`. `encrypted` is a book under DRM, which is never converted.

- `PUT` answers `202` with the conversion while it runs (`Retry-After: 2`,
  `Location` the same path), `200` when it is already ready, and `422` with
  the conversion when it failed at once (`unsupported_source`,
  `source_too_large`). A `PUT` after
  a failure tries again; one while it runs joins it.
- `GET` answers `200` with the conversion, `404 not_found` when none was
  asked for here (or it was dropped or evicted).
- `GET .../content` serves the file as the content route does: ranges,
  `download=1` for an attachment named after the book with the new
  extension, immutable caching. `409 not_ready` with `Retry-After` while it
  runs; `422` with the failure's code when it failed.
- `DELETE` answers `204`, or `404 not_found` (nothing finished to drop).

Codes for all: `400 bad_media_id`, `400 bad_format` (not `epub`),
`400 same_format` (the book's file is already EPUB),
`422 not_a_book` (the media is not a book's file), `404 not_found` (this
node cannot read the source), and `503 conversion_unavailable` with
`scope: node` when this node has no conversion (not built, not enabled):
another node may have it. Conversions are kept on the node that made them;
another node converts again.

## Maintenance liveness

The catalogue gives Dagda's collector two live sets:

- artwork `ObjectId`s, and keyframe indexes, join the DATA live set;
- the manifest and shard `ObjectId`s, including those of roots held in a recorded conflict, join the CONTROL live set.

The inventory counts as complete only when the metadata view is current and the catalogue root is readable and converged; an incomplete inventory sweeps nothing. Sweeps run only on a node with `maintenance.collect_garbage` set (see [Garbage collection](operations.md#garbage-collection)).
