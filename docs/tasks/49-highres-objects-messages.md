# Task 49: messages, speech bubbles, roadside objects and poles at high resolution

**Status: owner-accepted on 2026-12-23** ("Ficou bom"), after playing it at 4×,
16:9, 60 fps. Not part of v0.8.0.

## Owner request

Draw the speech bubbles, the loose sprites (plants, barrels and so on) and the
poles as vectors at N×. Leave the stage backgrounds alone: that is a much larger
job. The rules of [task 47](47-highres-cars.md) apply: sharp vectors consistent
with the original art, no smoothing filter, no raster art, native fallback for
anything not recognised, 1×/Off and 2P unchanged.

## Result

Design: [HIGHRES.md §18](../HIGHRES.md).

| Group | Drawings |
|---|---|
| Messages | 26: 11 notices and 15 speech bubbles; plus lap digits 2 to 7 and PAUSE |
| Player's name on the grid | Any name, from a full alphabet |
| Roadside objects and pick-ups | All 42 used by the 64 races |
| Poles `$83/$84/$BD` | Shaft and head |
| Tunnel lamps `$82` | With the native widths and colours |

Fixed on the way: a one-row strip of scenery could show at the top of a tunnel
mouth at N×. It came with task 46 and is therefore in v0.8.0.

The start/finish gantry (`$8A`) stays native: a plain red rectangle on two columns
of straight bands. `$FC/$FD/$F8/$F9` are the tunnel mouths, drawn since task 46.

## Checks

All at 4×, 16:9 on the development Mac, on commit `865c1c5`.

| Check | Result |
|---|---|
| 17 races, 1,500 frames each (3, 5, 9, 12, 17, 20, 22, 24, 27, 33, 36, 41, 45, 50, 53, 57, 63) | No promoted object, car or message left native; the only pieces never promoted are the gantry and the tunnel mouths |
| Six ordinary races and seven driven off the road (`hud_vector_probe.py`) | All pass; manifests empty |
| CPU, objects as vectors against native ones | 0.7 to 0.9 ms more per step; about 12 to 13 ms in all |
| Two-player split check | 7,901 frames identical |
| Stock regression (`tools/regression.py`) | All frame, audio and page hashes match; manifests empty |

## Not verified

- A real Steam Deck.
- Shimmer of the plants at 60 fps was judged by the owner's eye, not measured.
