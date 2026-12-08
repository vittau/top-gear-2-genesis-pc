# Task 44: Frankfurt (Germany 3) falls back to a native road at N×

**Status: reproduced locally (2026-12-08); not fixed.** Any change to the
high-resolution road is restricted to **Opus, Fable or Sol** (`AGENTS.md`).
Read `HIGHRES.md` §13 and task 41 first.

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
