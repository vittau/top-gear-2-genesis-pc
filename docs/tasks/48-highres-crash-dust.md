# Task 48: crash poses and wheel dust at high resolution

**Status: implemented on branch `highres-crash` (2026-12-23), waiting for the
owner's visual check.** No release until the owner says so.

## Owner rules

Same as [task 47](47-highres-cars.md): sharp hand-made vectors consistent with
the original art, no smoothing filter, no raster art, native fallback for
anything not recognised, 1×/Off and 2P unchanged.

## What the game draws

Read from the ROM, so the sets are complete, not only what was seen on screen:

| Effect | When | Drawings |
|---|---|---|
| Spin | Hit at speed `$0C00` to `$11FF` | 8, mirrored for the other half of the turn |
| Rollover | Hit at speed `$1200` or more | 9, plus 9 pictures of the shadow on the ground |
| Jump | Over a log or a hedge | 5 tilts, each with its shadow |
| Wheel dust | Skids, leaving the road | 12: smoke, dark clods, white clods, sparks (3 each) |

The game starts neither the spin nor the rollover in rain or snow, nor near a tunnel. In those
cases the car only slows down.

## Result

Design: [HIGHRES.md §17](../HIGHRES.md). The 22 car drawings were made by hand
and compared pixel by pixel with the originals: 87% to 98% of the native pixels
keep their colour, and the rest are on slanted edges and small details.

| Check | Result |
|---|---|
| Seven races driven off the road (`hud_vector_probe.py --crash`, races 5, 9, 17, 28, 33, 41, 50) | No unknown drawing, no native dust; manifests empty |
| Six ordinary races (0, 3, 20, 23, 41, 62) | No car left native; manifests empty |
| Jump, race 41 | Captured and checked by eye in all its tilts |
| CPU at 4×, 16:9 (development Mac) | About 1 ms more per frame than native cars, as before this task |
| First use of a spin or rollover drawing | At most 2.2 ms, once |
| Stock regression and two-player check | All picture and audio hashes match; 7902 two-player frames identical |

`tools/hud_vector_probe.py --crash` keeps driving off the road and fails when
the player's car is in no known drawing or any dust stays native. This is what
revealed the rollover and the jump, which the first captures did not contain.
The routine that picks the form of the car (`$00A6A0`) confirms there is no
other.

## Not verified

- A real Steam Deck.
- The yellow sparks: no captured race showed them. Their vectors were only
  rendered outside the game, from the ROM pictures.

## Seen on the way, not changed

- A rival crossing the edge of the original picture can stay native for one
  frame (8 of 7,200 frames in six races). It comes from the S4 rule that a car
  is only replaced when all its displayed sprites match.
