# Task 44: Frankfurt (Germany 3) falls back to a native road at N×

**Status: done — fixed on `main` (`09124e0`) and accepted by the owner on
2026-12-08** after playing Frankfurt at 4× with 60 fps ("Funcionou bem.
Frankfurt, e a pista suave."). Any
change to the high-resolution road is restricted to **Opus, Fable or Sol**
(`AGENTS.md`). Read `HIGHRES.md` §13 and task 41 first. The cause and the
evidence are in [Result](#result) below.

## Symptom

The owner played a championship started with the CHEATS page at internal
resolution 4×. Germany race 2 (Cologne, index 21) rendered correctly; the next
race, Germany race 3 (**Frankfurt**, index 22, descriptor `$01C8DC`), rendered
the road at native resolution. He had played other fog races before without
noticing a problem.

## The CHEATS page is not the cause, and neither is the fog class

Reproduced with no cheat at all, using the project's own driver
(`tools/check_highres.py drive`, which enters a race through the password
route), `--scale 4 --mode 16:9`, same route for all three:

| Track | Index | Downscale mean diff (N× vs 1×) | Reading |
|---|---:|---:|---|
| **Frankfurt** | 22 | **2.21** (big-diff ratio 0.0051) | picture ≈ native upscaled: the N× model declined |
| Cologne | 21 | 16.85 (0.0160) | re-rasterised at N× |
| Bordeaux | 4 | 15.52 (0.0090) | re-rasterised at N× |

Bordeaux is the other fog-class race (same descriptor bit 3 as Frankfurt) and it
**is** re-rasterised, so the fog class is not the trigger: this is
**Frankfurt-specific**. The page writes once at the race load and never touches
the renderer (task 43), so it only made the race reachable sooner.

The canvas itself is fine: the Frankfurt capture is 1424×800 (356×200 at 4×),
so the picture was recognised as a 1P race and the overscan crop applied; what
falls back is the road (and the S4 actor promotion with it).

The audit's own run in this configuration also reports "no visible stripe
centres were measured" and "road artefacts failed" for all three tracks, so
those lines are **not** the signal here — the downscale comparison is. My short
900-frame invocation is not the qualified configuration; a real audit needs the
S3 procedure in `HIGHRES.md` §13.4.

## What to find

1. Why the row model rejects Frankfurt. Instrument `model_road`
   (`game/tg2_highres.c`) for this track and count, per captured row, which
   gate rejects: plane-B atlas family, the silhouette/centre fit, the inner
   colour boundaries, or a short/incomplete capture. The rejection reason is
   the deliverable, not a guess.
2. Compare Frankfurt's cross-section with Cologne's in the same frame pair:
   same atlas family? Same palette banks? Frankfurt's road has an unusually
   wide grey plane-A shoulder and a long straight, which may put the road
   silhouette against a flat, low-contrast background.
3. If the row data is genuinely insufficient, decide with evidence whether the
   fallback is correct (and document it) rather than widening a threshold.

## Reproduction

```sh
flock ~/.cache/tg2-heavy.lock python3 tools/check_highres.py drive \
  --track frankfurt --scale 4 --mode 16:9 --frames 900 --min-frames 600 \
  --shot-every 100 --out build/task44
# control
flock ~/.cache/tg2-heavy.lock python3 tools/check_highres.py drive \
  --track cologne --scale 4 --mode 16:9 --frames 900 --min-frames 600 \
  --shot-every 100 --out build/task44
```

`TRACKS` in `tools/check_highres.py` now carries `frankfurt`, `cologne` and
`bordeaux` (country/slot), so the directed captures need no ad-hoc scripts.
Captures from this session: `build/task44/drive/{frankfurt,cologne}-scale4/`.

## Acceptance

- The per-row rejection reason for Frankfurt, with the exact frames and rows.
- Either the road is re-rasterised at N× with S3's existing tolerances, or the
  limitation is documented with its cause in `HIGHRES.md` §13.5 and the
  release notes.
- Off/1× canonical hashes unchanged; Cologne, Bordeaux and the qualified
  tracks unchanged.
- Owner visual acceptance on the same Germany 2 → 3 sequence, at 4× and 60 fps.

## Result

### Cause: a hard-coded atlas palette, not the fog

The row model recognised the road by fixed palette nibbles (6 border,
13 lane mark, 14 asphalt, measured on the first tracks in `HIGHRES.md` §1.4).
A trace-only per-row rejection log (`TG2_ROAD_REJECT=<file>`, below) over the
same 900-frame drive gave:

| Track | Rows painted | Rows rejected because the seam texel is not road |
|---|---:|---:|
| Frankfurt (before) | 8,002 | **55,254** (seam nibble **12**) |
| Cologne | 78,215 | 0 |

Dumping the atlas rows (`TG2_ROAD_ATLAS_DUMP=<file>`) showed that every
measured track draws **the same road art** — verge | border | asphalt | lane |
… | lane on the seam | … | border | verge — with a different nibble set:

| Atlas | verge | border | asphalt | lane mark |
|---|---:|---:|---:|---:|
| Cologne, Bordeaux (and the tracks of §1.4) | 15 | 6 | 14 | 13 |
| **Frankfurt** | **14** | 6 | **13** | **12** |

On Frankfurt the seam (always a lane mark) is nibble 12, which the model did
not accept, and the verge is nibble 14, which it took for asphalt. So nearly
every road row was declined, and those rows kept their native pixels (the
handoff also saw the S4 actor promotion fall back there; after the fix the
Frankfurt drive reports 5 of 8 sampled actors promoted). Bordeaux has the same
fog bit but the standard palette, which is why it was fine.

### Fix

`tg2_road_asphalt()` / `tg2_road_nibble()` (`game/tg2_highres.h`) select the
set from the row's own exterior: the nibble at the atlas row's far end
(atlas x −256), which no road template reaches. Verge 14 → road {6, 13, 12};
anything else → {6, 14, 13}, exactly as before, so every row of every other
track is classified exactly as before. The same helper replaces the
hard-coded set in the 60 fps road envelope (`road_geometry()`,
`game/tg2_video_present.c`), the N× audit's lane classification and
`tools/check_road_artifacts.py`. No tolerance was widened.

The N× audit's hole rule also counted a coverage-blended lane edge as a
"verge pixel inside the road": on Frankfurt, asphalt `777777` + lane
`aeaeae` at ~50 % coverage is `939393`, nearest the fog verge `929292`.
Only a pure pixel (no interior boundary crossing it) can now be a hole.
That is audit-only (`GEN_ENABLE_TRACE`).

### Evidence (4×, 16:9, password route, 900 frames, `--min-frames 600`)

Rejection log after the fix (`build/task44/fix-*.txt`):

| Track | Painted rows, standard set | Painted rows, verge-14 set | Seam-not-road rejections |
|---|---:|---:|---:|
| Frankfurt | 7,723 | **57,157** | **0** |
| Cologne | 79,126 | 0 | 0 |
| Bordeaux | 70,725 | 0 | 0 |

N× road audit with NumPy available (`build/task44np/drive/*/road-artifacts-nx.json`):

| Track | Result | Max geometry error | Max stripe-centre error | Violations |
|---|---|---:|---:|---:|
| Frankfurt | **passed** | 0.55 px | 0.50 px | 0 |
| Cologne | passed | 0.80 px | 0.50 px | 0 |
| Bordeaux | passed | 0.78 px | 0.50 px | 0 |

Off/1× canonical hashes unchanged (`--hash-frames 60 --max-frames 400`:
frame 60 `0x2A0B972960C5E325`, frame 300 `0x1131D937D70234FD`); all four
execution manifests are empty in every run above, including a Frankfurt
`--race60` smoke at 4×.

Two corrections to the earlier reading:

- The "road artefacts failed" line seen for every track came from running
  `tools/check_road_artifacts.py` under a Python without NumPy: the checker
  never ran. Run `check_highres.py` under a Python with NumPy and Pillow
  (`build/venv`, or `uv run --no-project --with numpy --with pillow python …`).
- The whole-picture downscale mean is not a road-fallback signal. On this
  Mac `build/settings.ini` has `[mods.skies] enabled = 1`: the gradient is
  painted into the N× picture but not into the 1× reference dump, so every
  track with a gradient sky fails the 2.5 gate (Cologne 7–15, with or without
  actors, before and after this change), while Frankfurt's flat fog does not.
  Restricted to the rows below the sky (y ≥ 152), the same Cologne pictures
  score 0.9–1.4 and Frankfurt 0.6–0.7. With `TG2_ACTORS=0` the Frankfurt drive
  passes every gate (exit 0, downscale 1.53, `build/task44noact/`). The
  per-row rejection log is the road signal; run the downscale gate with sky
  gradients off.

### Trace tools (trace builds only; no effect on pixels or hashes)

- `TG2_ROAD_REJECT=<file>`: one line per built picture — frame, one code per
  native row (`S` stale, `N` no road template, `E` no road texel, `a`..`p` the
  seam nibble when it is not road, `B` too many runs, `P`/`Q` painted with the
  standard / verge-14 set), then `line:terrain/road` columns per painted row.
- `TG2_ROAD_ATLAS_DUMP=<file>`: `py` and the 512 palette indices of every
  captured road-template row.

### Not verified

- Stockholm (47) and San Francisco (63) were not driven; the fix is
  data-driven, so any other track with a verge-14 atlas follows the same rule.
