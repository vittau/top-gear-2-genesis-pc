# Project status (2026-12-30)

The latest release is [v0.8.5](../release/v0.8.5.md). See
[CONTINUATION.md](CONTINUATION.md) to resume work,
[ROADMAP.md](ROADMAP.md) for plans, [tasks](tasks/README.md) for specs and
[VALIDATION.md](VALIDATION.md) for test results.

## On `main`

| Area | State | Docs |
|---|---|---|
| Native 4:3 | Menus, all 64 races, results, shop and two-player split-screen. | [Validation](VALIDATION.md) |
| Widescreen | Adaptive follows the display, including Steam Deck. Fixed aspects and Centered or Edges HUD are available. Hide overscan crops empty single-player race bands by default. | [Widescreen](WIDESCREEN.md) |
| High resolution | Experimental 2×/3×/4× road, cars, HUD, weather, tunnels, messages and roadside objects. Stage backgrounds and split-screen retain native detail. Default 1×. | [High resolution](HIGHRES.md) |
| Sky gradients | Optional, off by default. | [Skies](tasks/42-gradient-skies.md) |
| 60 fps | Interpolated race pictures with stock simulation. | [Frame rate](FRAMERATE.md) |
| Audio | RACE SOUND offers effects, music or BOTH. Separate Music and SFX faders work in all modes. Alternate title music is optional. | [Audio](AUDIO.md) |
| Pacing | Overdue frames can skip interpolation. On the Deck at 4× the owner found the build of 2026-12-29 much steadier, with some stutters left. V-SYNC is optional, off by default. | [Performance](PERFORMANCE.md), [slow hosts](HIGHRES.md#19-cost-on-a-slow-host-2026-12-24) |
| Cheats | Pick a race, difficulty, money, upgrades and paints. Press APPLY CHEAT twice to arm the next race. | [Cheats](tasks/43-cheats-page.md) |
| Save states | Nine slots, state browser and rewind. Saves between races wait for the next race start. | [Validation](VALIDATION.md) |
| Settings | Launcher and in-game menu (Esc or Back+RB). Diagnostics are off by default. | [Options](RELEASING.md) |
| Packaging | Linux tarball and AppImage, Windows x64 zip and universal macOS app. The launcher identifies the ROM by CRC. | [Releasing](RELEASING.md) |

## Known limitations

- The owner has played Linux, Steam Deck and Apple Silicon macOS, and players
  report that Windows runs well. Intel macOS still needs a playtest, and the
  Windows settings fix (v0.7.1) still needs a confirmation.
- High resolution: performance gates per platform are open (S8). A resolution
  change applies at the next race start, not inside a running race.
- Menus, the shop and the results screens are shown in their original width,
  centred.
- Saving is unavailable on password and new-game setup screens.
- A loaded 2P race has only been shown resuming under the game's PAUSE.
- 60 fps adds 33 to 50 ms of display latency, and V-SYNC about two frames more.

[History: the road to v0.1.0](history/status-v0.1.0.md)
