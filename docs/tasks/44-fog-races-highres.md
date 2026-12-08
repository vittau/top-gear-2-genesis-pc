# Task 44: fog races fall back to the native picture at N×

**Status: owner report (2026-12-08), hypothesis mapped, not reproduced.** The
owner played a championship started with the CHEATS page at internal resolution
4×: Germany race 2 (Cologne, descriptor `$01C82E`) rendered correctly, and the
next race — Germany race 3 (Frankfurt, `$01C8DC`) — rendered the road at native
resolution. Read `AGENTS.md`, `HIGHRES.md` §13/§5.6 and task 41 before
changing anything. Any change to the high-resolution road is restricted to
**Opus, Fable or Sol**.

## Why the CHEATS page is not the cause

The page writes exactly the password loader's seven WRAM groups, once, at the
race load (`$001E58` / `$001F1C`, see [task 43](43-cheats-page.md)). It never
touches the renderer, the VDP or the host scale, and `pending` is consumed on
the first race load, so the second race runs with the page completely out of
the picture. What the page changes is **which race you reach**: it took the
owner straight to a race class that normal play reaches much later.

## The race class

The descriptor's flag byte bit 3 marks the **fog** class: `tg2_sky.c` maps
`flags & 8` to its `kind 2`, the `fog` sky rule. Only **four of the 64 races**
carry it:

| Index | Country / track | Descriptor |
|---:|---|---|
| 4 | France / Bordeaux | `$01BCA0` |
| 22 | **Germany / Frankfurt** | `$01C8DC` |
| 47 | Scandinavia / Stockholm | `$01D9DA` |
| 63 | U.S.A. / San Francisco | `$01E4BA` |

Germany race 3 is exactly index 22, which is what the owner's `race 2` +
`next race` sequence produces. S3 was only ever qualified on **Auckland,
Canada and Bavaria (rain)**; weather and fog sampling is listed as remaining
S5 work (`HIGHRES.md` §5.6, §13.5), and the one night race that was audited
(Ayers Rock, task 41) still fails. Fog is therefore a race class the N× road
has never been qualified on.

## What was ruled out

- **Raster entry forms.** The qualifier `tg2_race_picture()` accepts the three
  entries `$2C9D`, `$601E`, `$6042` at `$FFF9FE`. A raw-ROM scan for every
  `move.w #imm,$FFFFF9FE` found exactly those three and no fourth, so a fog race
  cannot install an unknown entry form. (The program is self-modifying and
  switches between exactly these three.)
- **The gate's other inputs.** `!(reg[12] & 15)`, `reg[16] == 0x11`, plane A
  `$C000`, plane B `$E000` and `$FF189E == 0` are all race-type independent,
  and the page never writes `$FF189E`.

Remaining candidate, most likely first:

1. **The road fit fails on fog rows.** The builder keeps native pixels for rows
   it cannot model (`tg2_highres.c`, "the feasible authored data is the
   fallback"). Fog flattens the road-versus-background contrast, so the
   silhouette/inner-boundary fit may reject the rows — the road then stays
   native while the rest of the picture is still N×.
2. **The picture is not recognised as a race.** Then the *black bands would
   return* (the same latch drives `tg2v_crop_race_ok`) and the HUD would stay
   native too. The owner did not check the bands ("não reparei").

## How to reproduce

The page now has a trace-only arm command, so a probe does not have to drive
the menu (menu presses and scripted pads do not mix):

```sh
# boot with a scripted route to a race, then arm index 22 from TCP
python3 tools/tcp_probe.py tg2_cheats --port 4400 \
  --args '{"action":"arm","country":5,"slot":2,"stage":0,"money":1023,"parts":3}'
```

Capture the presented frame at 4× (`screenshot presented=1`) and compare the
road with the same rows of Cologne (index 21) and Auckland (index 0). Local
attempt on 2026-12-08 reached the menu rather than the race; the reliable route
is the password route in `tools/tg2_qual_coverage.py` (`enter_race_password`,
which already supports a `slot` argument for exactly this kind of directed
race) or a long soak past race 2.

## Acceptance

- A 1×/N× same-frame crop pair of the Frankfurt road, showing whether rows are
  modelled or native, and the exact failing rows.
- Either the fog rows are fitted and rendered at N× with the same tolerances as
  S3's qualified tracks, or the limitation is documented (with the reason) in
  `HIGHRES.md` §13.5 and the release notes, and the page's behaviour is not
  presented as complete high-resolution support for those four races.
- Off/1× canonical hashes unchanged; no change for the qualified tracks.
- Owner visual acceptance on the same Germany 2 → 3 sequence.
