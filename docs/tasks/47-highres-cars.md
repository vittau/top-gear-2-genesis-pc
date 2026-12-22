# Task 47: high-resolution cars

**Status: done, accepted by the owner on 2026-12-22 and merged to `main`; not
released** (owner request, 2026-12-22). This lifts task 46's rule that cars stay as they
are.

## Owner rules

- Same approach as the HUD: sharp vectors, no smoothing filter.
- Mix an algorithmic check with hand-adjusted vectors until the result is
  consistent with the original art.
- The four grey exhaust pixels stand for perfect circles.
- The nitro flame is redrawn too.

## Result

Design: [HIGHRES.md §17](../HIGHRES.md). The three drawings were made by hand
and compared pixel by pixel with the originals: 93.6% to 95.4% of the native
pixels keep their colour, and the rest are on slanted edges.

| Check | Result |
|---|---|
| Six races, dry, rain and snow (`tools/hud_vector_probe.py`) | No car left native; manifests empty |
| CPU at 4×, 16:9, 60 fps (development Mac) | About 1 ms more per frame |
| Stock regression and two-player check | All picture and audio hashes match; 7902 two-player frames identical at 1× and 4× |

Not verified: a real Steam Deck. Crash poses and wheel dust are still native
pixels: [task 48](48-highres-crash-dust.md). So are speech bubbles, smoke and
other plain sprites.
