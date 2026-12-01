# Copied video on a transcode session: the plan stops predicting the output

Plan, 2026-11-29. Found from a viewer's report of stutters and slips on live-b on 2026-11-28, reproduced on live-b
the next day. In progress on `feature/copied-video-plan`.

**Step 1's answer (2026-11-29, on live-b, first-sample flags read from each fragment's `trun`):** yes. A generation
on the fixed grid opened mid-GOP: its first fragment's first sync sample was sample 24. And a third fault, on every
path, remux included: every fragment after the first opened with one non-sync sample, the keyframe at index 1.
`write_mux_packet` uses `av_interleaved_write_frame`, which holds packets until every stream has caught up;
`cut_fragment` flushed only the muxer (`av_write_frame(out, nullptr)`), so the previous GOP's last packet, still in
the interleaving queue, opened the next fragment. Linear playback mostly survives it; a fragment is not decodable
alone, although the playlist declares `EXT-X-INDEPENDENT-SEGMENTS`. The early moov flush already drained the queue
before its cut; the ordinary cut did not. Fixed alongside: `cut_fragment` drains the interleaver before every cut.

## What happens

A session whose audio is transcoded and whose video is copied has `plan.mode == transcode`
(`src/playback/playback.cpp:590`: the mode is transcode when either stream is transcoded). Two of the three places
that build its VOD plan pick the plan by that mode, not by what happens to the video:

- `reseek_hls_vod` (`src/media/media_engine_common.cpp:59`) takes the keyframe-indexed plan only when
  `mode != transcode`; otherwise `fixed_vod_durations`, a 2 s first fragment and then 4 s, the grid an encoder lays
  down for itself.
- It is reached on every seek (the seek fast-path, `playback.cpp:2459`) and on every new session after the first
  for the same media and preferences (the VOD plan cache hit, `playback.cpp:2304`). Only the first session gets the
  correct plan, from `prepare_hls_vod`, which does branch on `plan.video == copy`.

The cutter (`FragmentCuts::before_keyframe`, `src/media/media_engine.cpp:723`) cuts the copied video at the first
source keyframe at or after the planned time and then advances the planned time by one entry. With a fixed 4 s grid
and source GOPs longer than 4 s, the planned time falls behind; from then on every keyframe is a cut and the planned
time gains only 4 s per cut, so it never catches up. The playlist's own comment (`media_segments.cpp:306`) relies
on the plan predicting the output exactly, one fragment per entry. It no longer does:

| Fragment | Media start | Playlist start | Ahead by |
|---|---|---|---|
| 100 | 399.5 s | 398 s | +1.5 s |
| 150 | 701.5 s | 598 s | +103.5 s |
| 190 | 1,097.6 s | 758 s | +339.6 s |

(an HEVC 1080p source with a 250-frame maximum GOP, measured from the fMP4 `tfdt`/`trun` boxes; the timelines
themselves are continuous, no gap on either track.)

What the viewer saw follows from it. The client's position came from media time and its playlist from plan time:
after one generation it asked to resume about 250 s ahead of where the viewer was, and the viewer scrubbed back
(the slip). Its segment fetches stayed exactly 4.0 s apart while each fragment carried about 10 s of media, and it
re-seeked to its own position every few minutes from a full buffer (the stutters; the player-side mechanism is
inferred, not read in the client). The playlist also promises more fragments than the producer will emit, so the
tail of a long generation is never produced.

Delivery was not involved: segments were answered in 0 to 2 ms, the viewer class never waited, and the fetch cadence
never slipped.

A second fault on the same path, to confirm in step 1: `fixed_vod_durations` publishes `seek_ms` as exactly the
request with `seek_offset_ms` 0, and the copy branch of `run_pipeline` drops copied packets before that origin
(`media_engine.cpp:1518`). A copied track can only begin on a sync sample, so a generation started off a keyframe
may open mid-GOP.

## The fix

One rule, one definition: **the plan follows the video transform, not the mode.** Copied video is planned from the
keyframe index; transcoded video from the encoder's cadence; no video (audio only) from the fixed grid. The mode
stays what it is (a description of the session); nothing branches on it for planning.

1. **Prove the second fault first.** On a build Pi, a test that opens an audio-transcode, video-copy generation at a
   position between two keyframes and reads the first fragment: is its first video sample a sync sample, and what
   do `seek_ms`/`seek_offset_ms` say? Record the answer here before changing anything.
2. **One planning function.** Move the choice into a single function used by `prepare_hls_vod`, `reseek_hls_vod`
   and anything else that builds segment durations, keyed on `plan.video` (`copy` / `transcode` / `omit`). Remove
   the mode test in `reseek_hls_vod`. The cache hit and the fast-path then get the same plan a fresh preparation
   would. Check `subtitle_segment_durations_ms` (`playback.cpp:2723`) still follows the session's plan.
3. **Seek semantics by video transform.** Copied video: `seek_ms` is the keyframe at or before the request,
   `seek_offset_ms` the remainder, the same as remux today (and what the first session of this kind already
   publishes). Transcoded video: exactly the request, offset 0. Audio only: the request, offset 0.
4. **The cutter checks the plan.** The plan's promise is an invariant, so make a breach visible rather than
   silent: when a cut lands more than 0.1 s past its planned boundary, log one WARN at the generation's first such
   cut (media id, fragment, planned and actual time) and a count with the largest miss when the generation ends.
   No correction at run time: a correct plan is the fix, the log is how we would know of the next breach. (Built as
   logs rather than a Status counter: the journal is where a viewer's report is investigated.)
5. **Tests**, in `tests/test_transcode_timeline.cpp` beside the existing "plan predicts the output exactly" cases,
   with a generated fixture whose GOPs are irregular and some longer than the 4 s target:
   - audio transcode with video copy: fresh preparation, plan cache hit at another seek, and seek fast-path; each
     generation's fragment count equals the playlist's entries and every fragment's media start is within tolerance
     of its EXTINF position, to the end of the title;
   - the first video sample of every generation is a sync sample;
   - `seek_ms + seek_offset_ms == seek_requested_ms` on all three paths;
   - the cutter's breach counter stays 0 on these and rises on a deliberately wrong plan;
   - the existing remux and full-transcode cases unchanged.
6. **Docs.** `docs/streaming.md` "Where a seek actually starts" and the planner paragraph describe the rule by mode;
   rewrite them by video transform (current behaviour only). CHANGELOG entry.
7. **Clients.** For `mode: transcode` with `output.video.transform: copy`, `seek_offset_ms` can now be non-zero on
   every path (today it can be on the first session only), and EXTINF lengths follow the source GOP. Clients that
   honour the invariant need nothing; tell Core and every client first anyway (CLIENT-CONTRACTS).
8. **Verify on the cluster.** Deploy to one node, rerun `build/stutter/repro.py` (untracked) at the same positions:
   drift within tolerance across a whole generation, and the first sample of each generation a sync sample. Then the
   rolling deploy.

## Out of scope, noted

- `vod_plan_key` ends with `(session.preferences.mode != "remux" && false)`, a constant; remove it in step 2 if
  nothing reads it.
- live-b's undervoltage (dozens of events an hour at its evening peak, `throttled=0x50000`) did not cause this; it
  stays where it is.
