# Management API

`Manage` is the human control surface for catalogue exceptions and the MachaDFS namespace. It does not maintain a parallel metadata database: operations are translations onto the existing catalogue, catalogue-hint and MachaDFS primitives.

Any route under `/api/v1/manage` may also answer `409 catalogue_conflict` (the catalogue refused a concurrent change), `503 catalogue_unavailable`, `400 bad_json` or `400 bad_request`. A provider refusal that names a wait carries `error.retry_after_ms` and a `Retry-After` header in whole seconds, rounded up.

## Unmatched media

`GET /api/v1/manage/unmatched` returns only terminal semantic `no_match` records that still resolve to the same immutable `macha:` media identity, from every node: the node that scanned a file keeps its record, and the others list it from their last poll of that node (every 30 s), never waiting on a peer. A file since bound to a movie, episode or track, on any node, is not listed. Any node acts on any listed `{id}`. Deferred provider outages, queued work, active matching, files outside configured catalogue roots, and stale paths are not presented as files requiring manual matching. The response is `{count, items, conflicts, next_cursor}`, paged as every list is ([API conventions](api.md#lists)), with `count` the whole list; each item's `result` is the code the scanner recorded (for example `no_provider_match`, `no_media_candidate` or `media_not_live`), not a sentence. `conflicts` lists every file bound to more than one movie, episode or track, as `{media_id, item_ids}`, except a multi-episode file bound to several episodes of one season.

For one unmatched record:

- `GET /api/v1/manage/unmatched/{id}` answers `{item, probes}`: the record and the local filename and tag probe hypotheses;
- `GET /api/v1/manage/unmatched/{id}/matches?q=...&limit=...` searches existing catalogue leaf items as prospective manual bindings and answers `{query, matches}`; `q` defaults to a query suggested from the probes; `limit` is 0..50 (default 12, otherwise `400 bad_limit`);
- `POST /api/v1/manage/unmatched/{id}/match` with `{catalogue_item_id}` binds the immutable media identity to an existing movie, episode, track or book and answers `{"item"}` (`400 not_playable_item` for any other kind, `404 catalogue_item_not_found` for an unknown item); with `{ref}` it matches to a provider record instead (see below);
- `POST /api/v1/manage/unmatched/{id}/manual` creates normal manual catalogue metadata (including show/season or artist/album hierarchy, or a book's authors and series, as required), binds the file and answers `201` with `{leaf_item_id, items}` (see below);
- `POST /api/v1/manage/unmatched/{id}/retry` reopens normal scanner work at manual-rescan priority (`202 {"state": "queued"}`);
- `DELETE /api/v1/manage/unmatched/{id}` deletes the media file through MachaDFS and clears the exception record (`204`).

Every route on one record, reads included, verifies that the current path still has the media identity recorded when matching failed. A replaced or moved path therefore returns `409 stale_unmatched` instead of acting on different bytes. An unknown `{id}` is `404 not_found`.

A match by provider reference fetches the record, builds its hierarchy (reusing items already catalogued under the same ids), stages the provider's default artwork and binds the file, exactly as a scan match does. `ref` is one of:

- `tmdb:movie:<id>`;
- `tmdb:tv:<id>` with `season_number` and `episode_number`;
- `musicbrainz:release:<mbid>` with `track_number` and optionally `disc_number`;
- `openlibrary:edition:<olid>` or `openlibrary:work:<olid>`, which need no numbers.

It answers `200` with `status: matched`, `leaf_item_id` and the `items` written. Refusals leave the file unmatched: `400 bad_ref` (not one of the forms above), `400 not_playable_ref` (a show or release without its numbers), `400 provider_not_configured` (no TMDB token, or MusicBrainz or Open Library disabled), `404 provider_not_found` (no such record, or no episode or track with those numbers), `503 provider_unavailable` (the provider could not be reached or failed). Editor requests use their own provider connections, outside the scanner's per-batch request budget; MusicBrainz requests from the editor and the scanner share one pacing of one a second, and Open Library requests another.

An unmatched book's probes (`GET /api/v1/manage/unmatched/{id}`) carry `kind: "book"`, `authors` (credited order), `author` (the first), `series_name`, `series_index`, `isbn` and `language`, from the EPUB's own record or the path.

## Provider search

`GET /api/v1/manage/providers/search?q=...&kind=movie|show|album|book&year=&artist=&limit=` searches the metadata provider for a kind: TMDB for `movie` and `show`, MusicBrainz releases for `album` (`artist` narrows to releases credited to that artist), Open Library works for `book` (`artist` is the author). `limit` is 1..50, default 10. It answers:

```json
{"status": "ok", "results": [
  {"ref": "tmdb:movie:335984", "provider": "tmdb", "kind": "movie",
   "title": "Glass Harbour 2049", "year": 2017, "overview": "...",
   "catalogue_item_id": "tmdb:movie:335984"}
]}
```

`ref` is what a match by provider reference takes. `year` is `null` when the provider gives none; an album result adds `artist`, a book result `author`. `catalogue_item_id` is present only when the catalogue already holds the item a match would write. Codes: `400 bad_query` (no `q`), `400 bad_kind` (missing or not one of the four), `400 bad_year`, `400 bad_limit`, `400 provider_not_configured`, `503 provider_unavailable`.

## Provider artwork

`GET /api/v1/manage/providers/artwork?ref=...&role=...` lists the images a provider has for one role of a reference:

- `tmdb:movie:<id>` and `tmdb:tv:<id>`: `poster`, `backdrop`;
- `tmdb:tv:<id>` with `season_number`: `poster` (the season's);
- `tmdb:tv:<id>` with `season_number` and `episode_number`: `still`;
- `musicbrainz:release:<mbid>`: `cover` (the Cover Art Archive's front images);
- `openlibrary:edition:<olid>` and `openlibrary:work:<olid>`: `cover` (the record's covers).

`season_number` and `episode_number` are query parameters; a value that is not a number is `400 bad_number`. A provider's options are cached for a while, so repeated requests do not call it again.

It answers `{"status": "ok", "options": [{option_id, role, width, height, language, preview_url}]}`. `width`, `height` and `language` are `null` when the provider does not say; `preview_url` is the provider's own small image, for the client to show directly.

`POST /api/v1/manage/providers/artwork/choose` with `{item_id, role, option_id}` fetches that option at full size, stores it as catalogue artwork and makes it the item's only artwork for the role. The reference is the item's own: a TMDB movie or show is its own record, a season or episode is its show's with its own numbers, an album is its MusicBrainz release, a book its Open Library edition or work. An item with none (a manual item) names one with `ref` (and `season_number`, `episode_number`). The choice locks the item against the scanner unless the body says `"lock": false`. It answers `{"status": "chosen", "item": ...}`.

Codes, for both: `400 bad_ref`, `400 bad_role` (not a role that reference offers), `400 bad_number`, `400 provider_not_configured`, `404 provider_not_found`, `503 provider_unavailable`; for a choice also `404 not_found` (no such item), `400 no_provider_ref`, `404 option_not_found` (not an option the provider lists for that role now).

## Provider release tracks

`GET /api/v1/manage/providers/musicbrainz/releases/{mbid}/tracks` lists the tracks of one MusicBrainz release, `{mbid}` being the id in a `musicbrainz:release:<mbid>` reference. It answers:

```json
{"status": "ok", "tracks": [
  {"disc_number": 1, "track_number": 4, "title": "...", "length_ms": 215000,
   "recording_id": "<mbid>"}
]}
```

Tracks are in the release's own order: its media in sequence, each medium's tracks in sequence. `disc_number` is the medium's position and `track_number` the track's position on that medium, the numbers a match by provider reference takes. `title` is the track's title on this release, which may differ from its recording's title. `length_ms` is the track's length, or its recording's when the track has none; `recording_id` is the MusicBrainz recording. `disc_number`, `track_number`, `length_ms` and `recording_id` are `null` when MusicBrainz gives none. A release without media answers an empty `tracks`.

Codes: `400 bad_ref` (`{mbid}` is not a MusicBrainz id), `400 provider_not_configured`, `404 provider_not_found` (no such release), `503 provider_unavailable`. The request to MusicBrainz shares the one-a-second pacing of every other MusicBrainz request the node makes, and waits its turn rather than being refused; a release already fetched is answered without one.

Provider search, artwork and release tracks need the manager role even to read, since they make the node call the provider on the caller's say-so.

## Manual entry

Manual entry names its parents either by title or by id. By id, the item joins an existing hierarchy, such as a show the scanner matched, instead of creating a `manual:` one beside it:

- an episode takes `season_id` (the episode takes that season's number), or `series_id` plus `season_number`, which reuses that show's season with the number or creates one under the show; otherwise `series`, `series_year`, `season_number` as titles;
- a track takes `album_id`, or `artist_id` plus `album`, which reuses that artist's album with the title (and `year`, when given) or creates one under the artist; otherwise `artist`, `album` as titles;
- a book (`kind: "book"`) takes `title`, its authors as `authors` (names, in credited order) or `author` (one name), or an existing author as `author_id`; optionally `year`, and a series as `series` (a name) with `series_index`, or an existing series as `series_id`. Authors and series named by title are created, or joined when an item of that name exists.

Existing parents are referenced, never rewritten. A named id that does not exist is `404 parent_not_found`; one of the wrong kind is `400 bad_parent_kind`. Both state `error.parent_id`; `bad_parent_kind` adds `error.expected_kind` and `error.parent_kind`. The unmatched record is left in place when a request is refused.

Every item manual entry writes carries the metadata lock (`external_ids.macha_metadata_locked = "1"`), so a later scan does not overwrite it, unless the body says `"lock": false`.

A manual item may bind a file anywhere in MachaDFS. A complete catalogue scan unbinds from manual items only files gone from the namespace altogether; the item itself stays, with no files if its last one went.

Artwork for manually created metadata uses the ordinary catalogue artwork endpoint. It remains DATA and follows normal placement, replication, repair and GC.

## Catalogue articles

Titles are sorted, and found, without their leading article. The words are one setting for the whole cluster, stored with the catalogue.

- `GET /api/v1/manage/catalogue/articles` answers `{"articles": ["the", "a", "an"], "set": false}`; `set` is false while they are the built-in ones.
- `PUT /api/v1/manage/catalogue/articles` with `{"articles": ["the", "la", "l'"]}` replaces them and answers the same. An empty list sorts titles as written. An article ending in an apostrophe needs no space after it. At most 64 words, each non-empty, at most 32 bytes, with no space or control byte: otherwise `400 bad_articles`.

Changing them reorders every list, so cursors made before are refused with `400 stale_cursor`.

## MachaDFS namespace

`GET /api/v1/manage/filesystem?path=/...` lists the MachaDFS directory exactly as represented by namespace metadata, as `{path, parent, entries, next_cursor}` paged by entry `name`; a path that is not a directory is `400 not_directory`. Catalogue bindings are optional annotations and never gate browsing.

Namespace mutations use the ordinary MachaDFS operations:

- `POST /api/v1/manage/filesystem/mkdir` with `{path}` answers `201 {path}`;
- `POST /api/v1/manage/filesystem/rename` with `{path, destination, no_replace}` answers `200 {path}`, the new path; `no_replace` defaults to true;
- `DELETE /api/v1/manage/filesystem?path=/...` answers `204`; no `path` is `400 missing_path`, and `/` is `400 root_delete`.

A refused namespace operation is `filesystem_error`: `404` for a missing path, `409` for an existing target or a non-empty directory, `400` otherwise.

Rename is also the move primitive. It changes namespace metadata, including a directory subtree, without copying or re-hashing unchanged media extents. No-replace is the default so a stale browser cannot overwrite an existing target. Directory removal follows MachaDFS `rmdir` semantics: only an empty directory is removed.

Unmatched hint paths are migrated with management-initiated namespace renames, while their immutable media identities remain unchanged.

A FUSE namespace operation wedged on a non-retryable backend error blocks the publication queue behind it, and is never skipped automatically. `GET /api/v1/manage/filesystem/blocked-namespace-operation` reports it (`sequence`, `kind`, `path`, optional `destination_path`, `error_code`, `error_message`, `blocked_for_ms`; `404 not_found` when nothing is blocked), and `POST /api/v1/manage/filesystem/blocked-namespace-operation/skip?sequence=N` abandons it (`204`; `400 missing_sequence` or `400 bad_sequence` for no or a malformed `N`; `409 not_blocked` unless `N` is the operation still blocked).

### Parked publications

A FUSE write whose publication keeps failing transiently is retried with
exponential backoff and, once it exhausts its retry budget (see
`fuse.publication_retry_*` in the configuration guide), is parked: its bytes
stay in the spool and journal and it leaves the loader queue so the rest of
the cluster keeps publishing. It is tried again by itself whenever cluster
membership changes or a storage backend comes or goes; the routes below act
on it sooner.

- `GET /api/v1/manage/filesystem/parked-publications` → `{"parked": [{inode, path, error_code, error_message, attempts, failing_for_ms, parked_for_ms, pending_bytes}]}`
- `POST /api/v1/manage/filesystem/parked-publications/{inode}/retry` - reset the retry budget and re-queue the publication (`204`; `409 not_parked` if that inode is not parked).
- `POST /api/v1/manage/filesystem/parked-publications/{inode}/abandon` - drop the unpublished generation from the spool, exactly as a corrupt spool record is dropped (`204`; `409 not_parked` if not parked, or while writes to it are still landing).

An `{inode}` that is not a number is `400 bad_inode`.

`diagnostics.filesystem.parked_publications` and
`diagnostics.filesystem.publication_retries_backed_off` in
`GET /api/v1/status/diagnostics` carry the counts.

## Metadata conflicts

When two branches of the namespace changed the same path (or the catalogue
root) concurrently and are reconciled, the merge installs the alternative
with the later modification time (for the catalogue root, the one with the
greater dot), which is what the namespace serves, and records both
alternatives as a first-class conflict. A
conflict leaves the snapshot in one of two ways: a later mutation of its
subject decides it (any write to or removal of the path, or a new catalogue
root - the later write *is* the resolution, and the record is pruned at the
next commit or merge), or an operator resolves it here. A resolution is
itself a change of the subject, even when it keeps the value in place, so a
head that has not seen it does not bring the conflict back.

- `GET /api/v1/manage/metadata/conflicts` → `{"generation": N, "conflicts": [{id, kind: "namespace_entry"|"catalogue_root", key, installed: "left"|"base", left_head, right_head, base, left, right}]}` - `installed` names the alternative the namespace holds until the conflict is decided. It is `left` for a conflict recorded by a merge, whose `left` is the value in place, `right` the other alternative and `base` `null`. It is `base` on a record whose `base` is the value in place. For a namespace entry `base`/`left`/`right` are `{type, size, mtime_ns, version, extents}`, with `extents` the extent count, or `null` (absent); for a catalogue root they are object ids or `null`. `left_head` and `right_head` are all zeros on a namespace-entry conflict recorded by a merge.
- `POST /api/v1/manage/metadata/conflicts/{id}/resolve?choice=left|right|base` - installs that alternative for the subject and drops the record in one metadata commit; `choice=base` on a record whose `base` is `null` removes the path, or clears the catalogue root (`204`; `409 not_standing` if the conflict is no longer standing; `400 bad_choice`). Both routes answer `503 metadata_unavailable` while no metadata snapshot is available.

`diagnostics.metadata.{conflicts, namespace_conflicts, catalogue_conflicts}`
in `GET /api/v1/status/diagnostics` are the standing counts;
`conflicts_superseded` and `conflicts_resolved` count the ones that left the
snapshot since this process started. `diagnostics.metadata.tombstones` is
the retirement-tombstone count carried in the snapshot.

## Management root and cluster identity associations

`GET /api/v1/manage` answers `{api: "manage", version: 1, privileged: false, resources, actions}`, naming the management resources (`unmatched`, `filesystem`, `catalogue_articles`) and actions (`identity_association_reset`, `node_identity_association_reset`) beneath this prefix.

Cluster-wide endpoint identity resets are exposed as:

- `POST /api/v1/manage/identity-associations/reset`
- `POST /api/v1/manage/nodes/{node_id}/identity-association/reset`

The general action accepts `host` plus optional `port`, optional `node_id`, and optional `reason`. Without `node_id` an administrator can clear an association even after the stale node identity is no longer known. Without `port` the reset covers every advertised port on that host. Codes: `400 host_required`, `400 bad_port` (not 1..65535), `400 bad_node_id` (not 32 hex characters).

The node action takes optional `reason` and finds the node's endpoint from membership, then from its persisted node status; with neither it is `404 node_endpoint_unknown`.

A reset is a durable distributed tombstone, not node deletion. It removes matching live membership, telemetry and RPC endpoint associations and closes matching cached sessions. Persisted node status and MachaDFS data are retained. Retired identities are excluded from the ordinary cluster node list, health and capacity totals; `GET /api/v1/status/nodes/{node_id}` retains an explicit `state: "retired"` audit view.

Association reset is also a recovery action and therefore does not require
metadata to be writable. The request synchronously applies only the small,
locally durable operational tombstone and returns `202 Accepted` with
`{reset, audit_state: "queued", metadata_persisted, metadata_generation, persistence_error}`. Peer propagation and the cluster-metadata audit run
asynchronously and can never extend request latency. The response therefore
reports `metadata_persisted: false` and null `metadata_generation` and `persistence_error`; these
fields describe the queued audit rather than failure of the already-effective
local reset. Reachable peers persist the operational tombstone during
background propagation and subsequent identity-reset exchanges.

The tombstone is a freshness boundary. Pre-reset gossip cannot recreate the invalidated mapping, and stale `NodeInfo` references are rejected rather than silently routed to a replacement node. A subsequent directly authenticated peer may establish a fresh association at the endpoint. Reset records contain an epoch, reset timestamp, initiating node, and optional reason for operational auditability; applying the same or an older epoch is idempotent.

## Accounts and roles

Every HTTP route requires a session bearer token from `POST /api/v1/session`. The only routes reachable without one are that route itself, `GET /api/v1/health`, the web client's static files, and capability URLs that carry their own authority in the path or query (playback stream URLs and signed artwork URLs). A session carries the roles of the account behind it, and each route is gated on those roles in one place before dispatch. Hiding a section in a client is presentation; the gate is the enforcement.

A session minted on one node works on every node. It is pushed to the others when it is minted; a node that joins the cluster later, or comes back after being away, is sent every session the others hold, so a token is good on every node whenever it was minted. Until a node new to the cluster has been caught up, which takes moments, it may refuse a token the others accept with `401`; a client should not treat one node's `401` as a sign-out.

Roles are capabilities rather than a ladder - importing does not imply managing, and managing does not imply handing out accounts. There are exactly two implications: `importer`, `manager` and `manage_users` each imply `media_viewer`, and `media_viewer` implies `view_status`.

| role | grants |
| --- | --- |
| `view_status` | cluster and node health |
| `media_viewer` | every read, playback, and your own password |
| `importer` | acquisition and ingest |
| `manager` | files, namespaces, catalogue edits and matches, identity-association reset, status connectivity checks |
| `manage_users` | add, edit and remove accounts |

`view_status` is the weakest capability: everything implies it, it implies nothing, and it is grantable on its own. That is what makes cluster health independently addressable - an operator who wants it visible to unauthenticated visitors grants the `anonymous` account `view_status` and nothing else, while an account granted nothing at all cannot see health either. Implication is expanded both when an account's roles are written and when a session is minted.

Two accounts exist on every cluster. `root` holds every role; `anonymous` is what an unauthenticated visitor is, and holds `media_viewer` at first. Neither can be renamed or deleted, and `anonymous` has no password and cannot be given one (`409 no_password`); in every other respect they are ordinary accounts. Anonymous access is controlled by editing the `anonymous` account's roles, not by configuration, so it takes effect on the next session rather than on restart - this is what decides what a television, which cannot practically type a password, is able to reach. `session.allow_anonymous: false` turns the mechanism off entirely.

At least one account always holds `manage_users`. Removing the role from the last account that has it, or deleting that account, is refused with `last_user_manager` - `root` included, whose roles are otherwise ordinary. The rule is about the role, not any particular account, so it moves as the role moves.

### Sessions

- `POST /api/v1/session` with `{"credentials": {"username", "password"}}` signs in; with no `credentials`, or an empty object, it mints a session for the `anonymous` account. It answers `201` with `{id, roles, created_unix_ms, expires_unix_ms, user_id, username, password_policy: {min_password_length}, token, token_type: "Bearer"}` (`user_id` and `username` only for an account). Codes: `400 unsupported_credentials` (any other shape), `401 invalid_credentials` (the same for an unknown user and a wrong password), `403 anonymous_disabled`, `429 try_later` with `Retry-After: 1` (the name is locked out after `session.failed_login_attempts` failures, or every password check slot is busy), `429 too_many_sessions`.
- `GET /api/v1/session` answers the caller's session in the same shape, without the token.
- `DELETE /api/v1/session` revokes it, on every node (`204`).

### Routes

- `GET /api/v1/users` - list, under `items`, paged by `username`. Credentials are write-only: this and every other route returns account records without password material.
- `POST /api/v1/users` - `{username, password, roles}`; `roles` defaults to `["media_viewer"]`. Answers `201` with the record and a `Location`. Codes: `400 bad_request` (no `username`, or a bad `roles`), `400 password_required`, `400 password_rejected` (shorter than 8 characters), `409 reserved_username` (`root`, `anonymous`), `409 username_taken`, `507 too_many_users`.
- `GET|PATCH|DELETE /api/v1/users/{id}` - `PATCH` accepts `password` and/or `roles` (`400 bad_request` with neither). `DELETE` answers `204`; `409 cannot_delete_self`, `409 reserved_user`. An unknown id is `404 not_found`.
- `GET|PATCH /api/v1/users/me` - anyone's own account (`DELETE` is `405`). `PATCH` accepts `password` only; a `roles` change here is `403 forbidden`, since otherwise it would be an escalation route for every account. Changing your own password returns a fresh session in the same response (`token`, `token_type`, `session_id`), so you are not signed out by your own change. An anonymous session has no account here and gets `404 no_account`.

A user record is `{id, username, roles, created_unix_ms, updated_unix_ms, credential_generation, version, mutable}`. The `mutable` block states what may be changed about it: `rename`, `delete`, `set_password`, `set_roles`, `required_roles` for roles pinned to that account, and `required_roles_reason: "last_user_manager"` when `manage_users` is pinned because no other account holds it. Read it rather than testing the username. A password check on any of these routes answers `429 try_later` with `Retry-After: 1` when every password check slot is busy.

A password change, a role change or a deletion retires every session that account had minted, on every node, as the record propagates. A role change does this deliberately: a session carries the roles it was minted with, so a demotion that left them alive would not take effect until they expired.

### Bootstrapping and recovery

Root's first password is chosen by the operator, never generated, and only its hash is stored. Before a new cluster's founding node (the one with no bootstrap peers) first starts, run, as the user the daemon runs as:

```
macha-users <state_path> <cluster.key> init
```

It asks for the password twice with echo off, refuses one shorter than 8 characters, and creates `root` and `anonymous`. A founding node with no accounts refuses to start and names this command.

A node with bootstrap peers is joining rather than founding, so it starts with whatever user table it holds. If the cluster it joins holds no accounts, its table stays empty, which means nothing can sign in - the node says so at startup and reports `diagnostics.auth.accounts_initialised: false` in `GET /api/v1/status/diagnostics`. Stop one node, run `init` there, and start it: the accounts replicate to the rest of the cluster.

If root's password is lost and no `manage_users` account can sign in, reset it the same way, with the node stopped:

```
macha-users <state_path> <cluster.key> passwd root
```

Recovery is offline only: there is no recovery key or endpoint. `macha-users` needs the node's state directory and the cluster key, and the node must be stopped, since a running daemon rewrites the table from its own copy. It also has `list`, `create <username> [--roles ...]` and `delete <username>`.
