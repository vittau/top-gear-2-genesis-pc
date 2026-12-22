# Task 48: crash poses and wheel dust at high resolution

**Status: not started.** The owner noted both points on 2026-12-22 after
accepting the vector cars ([task 47](47-highres-cars.md)). No release until the
owner says so.

## Open points

1. **Crash poses.** When the player's car crashes, its poses are still native
   pixels. `tg2_cars.c` knows only three drawings (straight, half turn, turn);
   any other art falls back to the native picture.
2. **Wheel dust.** The dust thrown by the wheels in some skids, and when the
   car leaves the road, is still native pixels over the vector car.

## Rules that still apply

Same as task 47: sharp hand-made vectors consistent with the original art, no
smoothing filter, no raster art, native fallback for anything not recognised,
1×/Off and 2P unchanged.

## Where to start

- Neither point has been studied yet: the number of crash poses and dust
  frames, their tiles and how the game draws them are unknown. Capture a real
  crash and a skid first.
- The car may be on plane A or in sprites depending on the race (HIGHRES.md
  §17). Check which one a crash uses.
- White smoke from the wheels and black specks beside them were seen in rain
  and off-road captures. Find out whether they are the same effect.
- `tg2_flame_vector` and `prepare_flames` (nitro flame) are the pattern for a
  small animated sprite: recognise the shape, take it out of the native row,
  paint it after the car.
- `tools/hud_vector_probe.py` counts `native_cars`, but its races contain no
  staged crash, so its pass does not cover these poses.
