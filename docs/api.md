# API conventions

What holds for every route under `/api/v1`.

## Lists

A list call answers its entries in the order of their key and takes two
query parameters:

- `limit`: entries per page, 1 to 1000. Without it the call answers the whole
  list as one page.
- `cursor`: the `next_cursor` of the previous page.

Every list answer carries `next_cursor`: a string to pass as `cursor` for the
next page, or `null` on the last. A cursor is a position, not a snapshot: an
entry added or removed between pages is seen once or not at all, never
twice. Cursors are opaque.

`400 bad_limit` and `400 bad_cursor` refuse a bad parameter.

| list | key |
|---|---|
| `GET /api/v1/catalogue/items` | the sort asked for: [Catalogue lists](#catalogue-lists) |
| `GET /api/v1/catalogue/search` | relevance; the cursor is a position in the ranking, `total` counts every match, and `limit` defaults to 50 |
| `GET /api/v1/catalogue/hints` | hint `id` |
| `GET /api/v1/manage/unmatched` | hint `id`; `count` is the whole list |
| `GET /api/v1/manage/filesystem` | entry `name` |
| `GET /api/v1/files/<directory>` | entry `name` |
| `GET /api/v1/files?hash=` | `path` |
| `GET /api/v1/ingest/jobs`, `GET /api/v1/torrents/jobs` | job `id` |
| `GET /api/v1/users` | `username` |
| `GET /api/v1/playback/sessions` | `session_id` |
| `GET /api/v1/live/sessions` | `session_id` |
| `GET /api/v1/live/channels`, `GET /api/v1/live/guide` | the sort asked for: [Find a live channel](streaming.md#find-a-live-channel) |
| `GET /api/v1/status/nodes` | node `id` |

## Catalogue lists

`GET /api/v1/catalogue/items` sorts, filters and counts on the server, so a
client can show any part of a large library without reading the rest.

| parameter | meaning |
|---|---|
| `type` | one kind of item; every kind without it |
| `parent` | only the children of this item |
| `author`, `series` | only the books naming this author or series; `series` wins when both are given |
| `title_prefix` | only titles that begin with this, at most 256 bytes |
| `sort` | `title`, `year`, `added`, each reversed by a leading `-`, or `number` |
| `limit` | as every list |
| `cursor`, `offset`, `title_from` | where the page starts: one of them at most |

- `offset` is a position in the sorted list, from 0. Past the end the answer is
  `200` with no items.
- `title_from` starts a list sorted by title at the first title that begins
  with it or lies beyond it, at most 256 bytes. It needs `sort` `title` or
  `-title` (`bad_query` otherwise), and sorts by `title` when `sort` is absent.
- `number` is an item's place in its set: season, disc, episode and track, or
  the index in the series. It needs `parent` or `series` (`bad_sort` otherwise).
- Without `sort`, an artist's children and an author's books go by `year`, any
  other set by `number`, and everything else by `title`.

The answer is `{"root", "total", "offset", "items", "next_cursor"}`. `total` counts
what the filters keep; `offset` is the first item's position among them,
however the page was asked for. `root` names the catalogue the page was read
from: pages with the same `root` fit together.

**Order.** Titles are compared by `sort_title`, or `title` where that is empty,
without a leading article, in Unicode's root collation: accents and case only
settle ties, and digits compare as numbers. An item without a year is last
under both `year` and `-year`. Equal items go by title and then `id`,
ascending under every sort but `-title`, which reverses throughout.
A `PATCH` that changes `title` without naming `sort_title` sets `sort_title` to the new
title, if it was empty or equal to the old one; any other `sort_title` is kept.

**Named items.** `?ids=a&ids=b` answers up to 100 items by `id`, in the order
asked, leaving out any that are not there. Beside it only `limit` is taken, no less than
the number of ids (`bad_limit` otherwise).

**Entries.** An item's own fields are `id`, `kind`, `title`, `sort_title`,
`synopsis`, `parent_id`, `year`, `season_number`, `episode_number`,
`disc_number`, `track_number`, `aliases`, `external_ids`, `media_ids`,
`author_ids`, `series` (`[{series_id, index}]`), `language`, `publisher`,
`published`, `artwork`, `added_ns` (when the catalogue first had it),
`revision` and `updated_ns`. Beside them every entry carries
`effective_artwork`, `availability`, `availability_members` (`{total, complete,
partial, unavailable, unknown}` for a set, otherwise `null`), `ancestors`
(`{id, kind, title, year}`, nearest first, at most 4: a track's album and
artist) and `references` (`{id, kind, title}`: a book's authors and series).

`400` refuses a parameter: `bad_type`, `bad_sort`, `bad_offset`, `bad_query` (two starting
places, a text or list of ids too long, `ids` with a parameter other than `limit`,
`title_from` under another sort),
`bad_cursor`, and `stale_cursor` when the order itself has changed since the
cursor was made (other articles, or a node with another collation): start the
list again.

## Catalogue search

`GET /api/v1/catalogue/search?q=...` ranks items by relevance to `q`
(`400 missing_query` without it). `kind` may repeat to keep several kinds
(`400 bad_kind` for an unknown one); `parent`, `author` and `series` filter as
in a list. `limit` defaults to 50 and the cursor is a position in the ranking.
The answer is `{"total", "items", "next_cursor"}`, `total` counting every
match, each item as in a list.

## Catalogue change feed

A client that keeps the whole catalogue reads only what changed.

- `GET /api/v1/catalogue/shards` answers `{"root", "articles", "shards": [{"index", "id"}]}`. There are always
  64 shards; an item stays in the one its `id` hashes to. A shard's `id` is the
  SHA-256 of its stored contents, or `null` when it holds nothing. `articles`
  are the words titles are sorted without.
- `GET /api/v1/catalogue/shards/<id>` answers `{"index", "id", "items"}`. The items carry their own fields
  only: no `availability`, `effective_artwork`, `ancestors` or `references`, and
  artwork without its `url`. A shard never changes, and is served `immutable`.

Read the list; when `root` has moved, fetch each shard whose `id` is new. A
shard replaced meanwhile is `404 stale_shard`: read the list again.

## Providers

`503 provider_unavailable` means a metadata provider (TMDB, MusicBrainz,
Open Library) could not answer. When the node knows how long until it may,
the error carries `retry_after_ms` and the response a `Retry-After` header in
whole seconds, rounded up. An editor request to MusicBrainz or Open Library
waits out a short backoff, and tries once more after a failure it can wait
out, before it is refused.
