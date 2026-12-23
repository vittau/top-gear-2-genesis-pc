# Task specs

Each file is the brief a worker got for one piece of work. Finished specs stay
as a record of what was asked; the results and evidence are in
`../VALIDATION.md` and the topic docs. Planned work that has no spec yet is in
[`../ROADMAP.md`](../ROADMAP.md).

New specs take the next number and follow the same opening: read `AGENTS.md`,
the machine-resource rules, and never trigger CI.

| # | Task | State |
|---|---|---|
| [01](01-baseline-bringup.md) | Native 4:3 baseline bring-up of Top Gear 2 (USA) | Done (on `main`, in v0.1.0) |
| [02](02-widescreen.md) | Adaptive widescreen for Top Gear 2 | Done (on `main`, in v0.1.0) |
| [03](03-60fps.md) | True 60 fps races for Top Gear 2 | Done (on `main`, in v0.1.0) |
| [04](04-ci-release-builds.md) | GitHub Actions release builds (Linux/Steam Deck, Windows, macOS) | Done (on `main`, in v0.1.0) |
| [05](05-music-and-sfx.md) | Music and sound effects at the same time | Done (on `main`, in v0.1.0) |
| [06](06-options-ui.md) | Player-facing options (controller-friendly) | Done (on `main`, in v0.1.0) |
| [07](07-hud-edge-anchor.md) | Edge-anchored HUD option for widescreen races | Done (on `main`, in v0.1.0) |
| [08](08-full-game-qualification.md) | Full-game qualification (complete races, tracks, modes) | Done (on `main`, in v0.1.0) |
| [09](09-60fps-physics-parity.md) | Make 60 fps races physics-identical to stock | Done (on `main`, in v0.1.0) |
| [10](10-track-coverage.md) | All-track coverage (16 tracks, rain, nitro) | Done (on `main`, in v0.1.0) |
| [11](11-widescreen-hill-margins.md) | Black widescreen margins on hills (owner-reported) | Done (on `main`, in v0.1.0) |
| [12](12-performance-audio-pacing.md) | Performance and audio pacing on low-end CPUs (owner-reported) | Done (on `main`, in v0.1.0) |
| [13](13-renderer-tunnel-flicker-overscan.md) | Widescreen renderer fixes from the second owner playtest | Done (on `main`, in v0.1.0) |
| [14](14-release-packaging-polish.md) | Release packaging polish (macOS .app, Linux AppImage, tagged draft releases) | Done (on `main`, in v0.1.0) |
| [15](15-audio-device-regression.md) | Real-device audio is broken (pops, dropouts, delays): owner bug, top priority | Done (on `main`, in v0.1.0) |
| [16](16-both-audio-real-play.md) | BOTH sound mode doesn't work in real play, and its menu text looks wrong (owner bug) | Done (on `main`, in v0.1.0) |
| [17](17-widescreen-menu-screens.md) | Widescreen for every extendable non-race screen | Deferred to the final phase ([roadmap](../ROADMAP.md#widescreen-on-the-other-screens)) |
| [18](18-music-tempo-reference.md) | Music tempo/pitch vs a reference (owner bug: music slightly slow, occasional speed changes) | Done (on `main`, in v0.1.0) |
| [19](19-vgm-tempo-and-logic-check.md) | Pin music tempo and check the music logic against the owner's VGM rips | Done (on `main`, in v0.1.0) |
| [20](20-both-dual-chip.md) | BOTH sound mode via a second virtual sound chip (owner bug: BOTH sounds like noise) | Done (on `main`, in v0.1.0) |
| [21](21-race-crop-overscan.md) | Crop the race's black bands (owner request) + HUD Edges map split | Done (on `main`, in v0.1.0) |
| [22](22-release-qualification.md) | v0.1.0 release qualification (every race, default options) | Done (on `main`, in v0.1.0) |
| [23](23-app-icon.md) | Project and application icon (owner request) | Done (on `main`, in v0.1.0) |
| [24](24-interior-label-650c.md) | Fix the skipped scene-init call at $00650C (release bug) | Done (on `main`, in v0.1.0) |
| [25](25-state-load-and-coverage.md) | Cross-session save states, then the 19 unreached races | Done (on `main`, in v0.1.0) |
| [26](26-owner-playtest-e586c00.md) | Bugs from the owner's e586c00 playtest (release) | Done; merged 2026-11-09, after v0.1.0 |
| [27](27-setup-screen-quickstate.md) | Save states on the car setup screen | Mapped, not started ([roadmap](../ROADMAP.md#save-states-on-the-car-setup-screen)) |
| [28](28-ntsc-scanlines.md) | Blargg NTSC filter and scanlines | Paused by the owner (2026-11-09), not started |
| [29](29-highres-design.md) | High-resolution rendering — ground truth and design | Done: `docs/HIGHRES.md`; owner decisions recorded in §9 |
| [30](30-clean-fm-and-pcm.md) | Clean FM, separate volumes, better engine/nitro PCM | Done: Music/SFX volume controls (live-safe). Clean FM and Clean engine samples were built, measured and dropped by the owner after listening (2026-11-09). |
| [31](31-highres-s1-s2.md) | High-resolution rendering, steps S1 and S2 (capture + engine seam) | Done (merged 2026-11-09) |
| [32](32-deck-aspect-and-quiet-logs.md) | Steam Deck feedback: device aspect, no logs in normal use | Done (merged 2026-11-09); owner confirmed it on a real Deck (2026-12-22) |
| [33](33-highres-s3.md) | High-resolution rendering, step S3 (road + background), experimental option | Complete; owner visually approved 2026-11-10, merged in `a205759`; Deck performance confirmed by the owner (2026-12-22) |
| [34](34-highres-s4.md) | High-resolution rendering, step S4 (detailed sprites at N×) | Owner-approved, merged in `a8041a2`. Pole detail: task 38; continuous actor growth: task 39. |
| [39](39-highres-continuous-actor-size.md) | Continuous actor growth at N× | Accepted default/rocks merged in `9f8345a`. Seven further ordinary kinds locally qualified on `vittau/tg2-highres-more-kinds`; HIGHRES §14.9 and four-scene play script ready. Ayers road work remains separate. |
| [35](35-linear-filter-highres.md) | Linear Filter has no visible effect in races after S3 (Deck playtest) | Complete; merged `87e926b`, owner approved local macOS playtest. Deck performance confirmed by the owner (2026-12-22). |
| [36](36-unify-runtime-menu-groups.md) | Unify Esc menu groups: Display/Graphics/Video → Video; Sound/Audio → Audio | Complete; merged `87e926b`, owner approved local macOS playtest. |
| [37](37-intermittent-race-menu-instruments.md) | Intermittent missing instruments in race-menu music | Done: BOTH persisted at boot diverted four bytes of the music driver's octave table; fixed, merged, owner approved. |
| [38](38-highres-poles.md) | Detailed compound poles at N× | Done, owner-accepted: poles `$83/$84/$BD` drawn from head/shaft model 0, smooth at 30/60 fps (`79bcd10`, `cd4bd79`). The start/finish banner now ends at its poles in widescreen (`25f142c`, accepted). |
| [42](42-gradient-skies.md) | Gradient skies: MODS → SKY GRADIENTS ON/OFF (default OFF) | Merged to `main` in `a57c5cd` (2026-11-16); Off byte-identical, 64 colours match the owner-approved table, fog horizon fix approved. Owner played and accepted it on 2026-11-16. Seam audit: [42-sky-seam-audit](42-sky-seam-audit.md). |
| [43](43-cheats-page.md) | CHEATS page in the in-game menu (country, race, difficulty, money, parts, paints) | Implemented; loader-exact writes, codec and race selection verified end to end (`tools/cheats_probe.py`). Arms from the menus or mid-race; installed at the next race load. |
| [44](44-frankfurt-highres.md) | Frankfurt (Germany 3) falls back to a native road at N× | Fixed on `main`: Frankfurt's atlas uses verge 14 / asphalt 13 / lane 12; the road set now follows each row's exterior nibble. N× road audit passes on Frankfurt, Cologne, Bordeaux. Owner played and accepted it on 2026-12-08. |
| [45](45-race60-road-motion.md) | 60 fps road motion steps at the game's picture rate | Done: stripe phase re-taken at the interpolated view position (`163ab73`); 60 fps road audit passes on Cologne and Frankfurt; owner accepted it on 2026-12-08. |
| [46](46-highres-s5.md) | HUD, weather and tunnels at N× (S5) | Done, owner-accepted 2026-12-22; merged to `main`, not released. |
| [47](47-highres-cars.md) | Cars at N× as vectors | Done, owner-accepted 2026-12-22; merged to `main`, not released. |
| [48](48-highres-crash-dust.md) | Crash poses and wheel dust at N× | Done, owner-accepted 2026-12-23; merged to `main`, not released. |
| [49](49-highres-objects-messages.md) | Messages, speech bubbles, roadside objects and poles at N× | Done, owner-accepted 2026-12-23; not part of v0.8.0. |
