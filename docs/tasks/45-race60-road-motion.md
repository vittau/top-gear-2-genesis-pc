# Task 45: 60 fps road motion steps at the game's picture rate

**Status: done — implemented on `main` (`163ab73`) and accepted by the owner
on 2026-12-08 after playing at 60 fps ("Ficou ótimo").** Owner decision: recompute the per-line
raster natively from an interpolated camera position (option 2), rather than
interpolating stripe-phase boundaries between pictures.

## Symptom

With 60 fps races on, the cars, scenery and curves move at 60 Hz, but the road
itself (lane marks, rumble/ground bands) "feels laggy". Cause, from
`game/tg2_video_present.c` and `docs/FRAMERATE.md`: the stock game completes
~20 pictures/s on an irregular 1/2/3-V-int cadence; synthesized pictures
interpolate only plane-B horizontal translation and matched sprites, and take
every discrete row state — atlas row (VSRAM B), palette bank, CRAM — from the
nearest real picture, switching at the midpoint. The stripe phase that shows
forward motion lives in exactly that discrete state, so it advances at the
game's picture rate.

## Evidence so far

### Player 1's road emitter is `$0079D6`, not `$007A10`

`HIGHRES.md` §1.2 named `$007A10`. That entry (after its buffer clear at
`$7A10..$7A50`) is **player 2's** emitter: position `$FF1D9E`, first line
`$FF1DBE`, depth table `$FF0C5E`, signature table `$FF6046` — constant in a 1P
race. Player 1's entry is `$0079D6`:

| Input | Player 1 (`$79D6`) | Player 2 (`$7A54`) |
|---|---|---|
| D5 view position (long) | `$FF1946` (P1 record `+$7C`) | `$FF1D9E` |
| D0 first road line | `$FF1966` | `$FF1DBE` |
| A2 per-line depth table, 6 bytes/line | `$FF065E` | `$FF0C5E` |
| A1 VSRAM staging | `($FF231A)+$38` | `($FF231A)+$370` |
| A4 per-line signature (words) | `$FF5F78` | `$FF6046` |
| D6 limit | `$FF17BC` | `$FF17BC` |
| D4 / D7 start | `$68` / `7+D0` | `1` / `$6E+D0` |

Both continue into the same per-line loop (`$7A82..`), which selects one of
three sub-emitter tables by descriptor flags (bit 3 → `$7CE4`, bit 4 →
`$7E78`, else `$7B08`).

### The per-line variant is a pure function of depth and position

Per picture: `seg = D5 >> 16`, `kind = $FF2F4A[seg]`,
`pattern = $FF8EBC + 4*kind`, `d1 = (D5 >> 14) & 3`,
`p = (D5 >> 4) & $3FF`. Per line: `d = z[line] + p` (`$7FFF` if negative),
`index = ((d >> 10) & 63) + d1`, sub-emitter `= table[pattern[index] & 15]`.
The sub-emitters write VSRAM B as template 1 (+0), template 2 (+`$90`),
templates 3/4 (`(base+D7)/2 − D7 + $120` / `+$168`) and store a signature word
(`+$90`, `−$90`, `0`, `0`, `+$48`, `−$48`).

`tools/road_phase_probe.py` reads every input and the signature table in one
frame poll and re-derives each line's sub-emitter. Cologne, 400 polls,
stock timing (`build/task45/phase/cologne/summary.json`):

| | |
|---|---:|
| Lines checked | 26,986 |
| Lines whose signature matches the re-derived sub-emitter | **26,813 (99.36 %)** |
| Polls explained by the current inputs / the previous picture's inputs | 273 / 127 |

The residual 173 lines sit in 41 polls on a crest (first road line 141–156),
2–10 lines each; consistent with the depth table and the view snapshot
updating at different points of a build. So for a given picture, the stripe
phase of every road line follows from (depth table, view position, kind,
pattern), which is what option 2 needs.

### The signature feeds a second raster list

`$006BFA` adds the player-1 signature table to word `+2` of each 8-byte line
record of the list at `($FF2328)+$3A`: the same line in the other list shows
the opposite member of its template pair (±144 rows for 1/2, ±72 for 3/4).
The displayed list pointer `$FF231E` alternates between pictures.

## Open questions (next steps)

1. Which list is shown on which V-int in stock, and does a picture's stripe
   phase alternate between the two lists? Measure the presented VSRAM B per
   line against both lists over consecutive V-ints.
2. Where the depth table and the view snapshot are written relative to the
   emitter, so a synthesized picture pairs inputs from one build.
3. Then implement: per synthesized row, keep the nearest picture's geometry
   and pair family, and choose the template-pair member from the variant
   recomputed at the interpolated view position (plus the alternate-list
   rule from 1). Stock and 60 fps Off must stay byte-identical.

## Implementation (2026-12-08)

- `game/tg2_road_phase.c`: a read-only `game_hook` at `$0079D6` records the
  emitter inputs per raster list (staging `$FF231A` equals the displayed
  `$FF231E`; emitter line i is screen line i+8). Each 60 fps picture keeps
  them; a synthesized row re-takes the stripe phase at the interpolated view
  position and switches only between members of the same template pair
  (same art and width). Family changes (1/2 ↔ 3/4) are counted and kept
  (`road_phase_family_kept`: 0 on Cologne and Frankfurt).
- Road audit format `TG2ROAD2` adds the re-phased authored row;
  `tools/check_road_artifacts.py` accepts a pair mate only as an exact
  translation of that row.
- Evidence: 60 fps road audit passed — Cologne 622 synthesized pictures,
  36,988 lines, 1,105 re-phased, 0 violations; Frankfurt 594 / 32,516 / 341,
  0 violations. Off and boot hashes unchanged (frame 60 `0x2A0B972960C5E325`,
  frame 300 `0x1131D937D70234FD`, also with 60 fps on). `tools/regression.py`:
  every Off case identical; On cases differ only in race frames 3120–5160, all
  WAVs identical; golden re-recorded and a second run passes. 4× + 60 fps
  Cologne N× audit passes (downscale failures are the sky-gradient setting,
  task 44). Manifests empty.
- Not verified: bit-4 tracks; family switches (none occurred on the measured tracks).
