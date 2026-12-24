# Current project state

Historical log, preserved verbatim: [continuation-log-2026-11.md](history/continuation-log-2026-11.md). Its old assignments, draft links and “next step” instructions are historical.

## Shipped

The latest public release is **v0.8.3**, tagged at `e577053` and published on
2026-12-24 ([release notes](../release/v0.8.3.md), CI run 51688904058, all
three platforms green). It adds the optional alternate title music
([AUDIO.md](AUDIO.md), MODS → ALT TITLE MUSIC, default OFF).

v0.8.2 was tagged at `e5b0e07` and published on
2026-12-24 ([release notes](../release/v0.8.2.md), CI run 51683386468, all
three platforms green). It fixes the lag spikes at N× on slow hosts
([HIGHRES.md §19](HIGHRES.md#19-cost-on-a-slow-host-2026-12-24)) and carries the
new application icon ([APP_ICON.md](APP_ICON.md)).

v0.8.1 was tagged at `8b112eb` and published on
2026-12-23 ([release notes](../release/v0.8.1.md), CI run 51458304265, all
three platforms green). It added to v0.8.0 the messages, speech bubbles,
roadside objects, poles and tunnel lamps as vectors at N× (task 49) and the fix
for the strip of scenery at the top of some tunnel mouths (`865c1c5`).

v0.8.0 was tagged at `ed06fa4` and published on
2026-12-23 ([release notes](../release/v0.8.0.md), CI run 51379456075, all
three platforms green; the macOS job only got a runner on its eighth attempt).
It added to v0.7.1 the vector drawings at 2×/3×/4×: HUD, weather and tunnels
(task 46), cars and nitro (task 47), crash poses, jumps and wheel dust
(task 48). Known cosmetic flaw, only above 1×: a thin strip of scenery can show
at the top of some tunnel mouths; fixed in v0.8.1.

v0.7.1 was tagged at `339233e` and published on
2026-12-09 ([release notes](../release/v0.7.1.md), CI run 48208010480, all
three platforms green). It only fixes saving the TG2 options on Windows
(issues #3 and #4, `36a29a2`): `tg2_options_save` replaced `settings.ini`
with `rename()`, which Windows refuses over an existing file; it now uses
`genesis_atomic_file_store`. Not yet confirmed on a Windows machine.

v0.7.0 was tagged at `90e1c50` and published on
2026-12-09 ([release notes](../release/v0.7.0.md), CI run 48207050609, all
three platforms green). It added to v0.6.0: detailed N× poles (task 38),
the smoother 60 fps road (task 45), Frankfurt at N× (task 44) and the
start/finish banner ending at its poles in widescreen.

v0.6.0 was tagged at `1852a9b` and published on 2026-12-08
([release notes](../release/v0.6.0.md), CI run 48075088827, all three platforms
green); it added the **CHEATS** page (task 43).

v0.5.0 was tagged at `09e3311` and published on 2026-11-16
([release notes](../release/v0.5.0.md), CI run 43895258840, all three platforms
green); it added the optional **SKY GRADIENTS** mod (task 42, default OFF).

v0.4.0 was tagged at `999d641` and published on
2026-11-12 ([release notes](../release/v0.4.0.md), CI run 43313690404, all
three platforms green). It contains everything in v0.3.0 (`7e19228`:
widescreen, 60-fps races, BOTH audio, save states, volumes, linear filtering,
high-resolution road/background, detailed actors with continuous growth, RT/LT
pedals, the native four-row setup carousel) plus:

- smoother N× road: bounded whole-band fit of silhouettes and inner colour
  boundaries within two native pixels ([road-wobble.md](reviews/road-wobble.md));
- BOTH engine sound kept across quickstate loads from the menus and rewinds
  (engine patch 0015, optional chip-1 trailer; older states still load —
  [engine-sound-load.md](reviews/engine-sound-load.md));
- launcher volume sliders and Race Sound labels, wrapped option help, the
  synced Race Sound page;
- the architecture review (Phases A–D and closing, `docs/reviews/`): safe patch
  application, `tools/regression.py` golden, release diagnostic guards, single
  version source, 16 area patches, native BOTH policy.

S3, S4, continuous actor growth and the road smoothing were owner-approved;
they are not unfinished assignments. Internal resolution defaults to 1×;
2×/3×/4× remains experimental and requires a restart. The skyline and some
special artwork retain native detail, and so do two-player races. The owner has played Linux, Apple Silicon macOS
and the Deck tarball, and confirmed on 2026-12-22 that Deck performance and
the RT/LT triggers are fine; Windows/Intel macOS still lack an owner playtest.
Preserve
the Deck user's extracted tarball folder, ROM/settings/saves and existing Steam
shortcut; do not require migration to AppImage.

Launcher enhancements continue to be presented as **mods**. Keep the finished
Music/SFX faders; the rejected Clean FM/engine-sample options must not return.
`tools/regression.py` needs Python 3.11+ (on the Mac use
`/opt/homebrew/bin/python3.14`).

## Open work

- **Alternate title music — done**, owner-accepted 2026-12-24, shipped in v0.8.3:
  MODS → ALT TITLE MUSIC, default OFF. See [AUDIO.md](AUDIO.md).
- **Lag spikes on the Steam Deck at 4× — fixed in v0.8.2, waiting for the owner's
  check on the Deck** (2026-12-24). v0.8.x could show almost no
  pictures once a frame cost more than 16.7 ms. Causes, measurements and what is
  left: [HIGHRES.md §19](HIGHRES.md#19-cost-on-a-slow-host-2026-12-24).
- **Messages, speech bubbles, roadside objects and poles at N× — task 49:
  done**, owner-accepted 2026-12-23, shipped in v0.8.1. Details:
  [task 49](tasks/49-highres-objects-messages.md). The stage backgrounds are
  still native; the owner put them off as a much larger job.
- **Crash poses and wheel dust at N× — task 48: done**, owner-accepted
  2026-12-23, shipped in v0.8.0. The spin, the rollover and the jump with
  their shadows, and the dust, smoke and sparks from the wheels are vectors.
  Details: [task 48](tasks/48-highres-crash-dust.md).
- **Frankfurt (Germany 3) native road at N× — task 44: done** (fixed on
  `main` in `09124e0`; the owner played Frankfurt at 4× with 60 fps and
  accepted it on 2026-12-08). Cause: the N×
  road model (and the 60 fps road envelope) recognised road texels by the
  fixed nibbles 6/13/14; Frankfurt's atlas draws the same art with verge 14,
  asphalt 13, lane 12, so ~55k rows per 900-frame drive were declined. The set
  now follows each row's exterior nibble; other tracks are unchanged (zero
  verge-14 rows on Cologne/Bordeaux). The N× road audit passes on Frankfurt,
  Cologne and Bordeaux with NumPy available (it never ran before: the checker
  needs NumPy, and the system Python lacks it). Details:
  [task 44](tasks/44-frankfurt-highres.md#result).
- **60 fps road motion — task 45: done** (`163ab73`, owner accepted on
  2026-12-08). Synthesized 60 fps rows re-take the stripe phase at the
  interpolated view position with the game's own emitter rule (player 1's
  emitter `$0079D6`); details in [task 45](tasks/45-race60-road-motion.md).
- **Detailed compound poles — task 38: done** (`79bcd10`, `cd4bd79`, owner
  accepted on 2026-12-08). Poles `$83/$84/$BD` are one N× actor drawn from
  head/shaft model 0 with the game's stacking, steady at 30 and 60 fps.
  Found while testing it: the start/finish banner crossed the widescreen
  margins; it now ends at its poles (`25f142c`, accepted). The kinds then
  left native were settled in task 49. See
  [task 38](tasks/38-highres-poles.md).
- [Ayers Rock road audit, task 41](tasks/41-ayers-road-audit.md): low-priority
  checker-versus-renderer diagnosis, not fixed. Stage 2 is **daytime**, not
  night. The owner found the road visually correct; the audit also fails with
  actors disabled. Compare failing 1×/N× rows before changing a renderer or
  threshold.
- **High-resolution S5 (HUD/effects/weather/tunnel art) — task 46:**
  done as vectors, owner-accepted 2026-12-22, shipped in v0.8.0.
  See [task 46](tasks/46-highres-s5.md). S6 (full combined N×/60-fps temporal
  qualification) and S7 (live scale changes) remain separate. See
  [HIGHRES.md](HIGHRES.md) and [ROADMAP.md](ROADMAP.md).
- [NTSC/scanlines, task 28](tasks/28-ntsc-scanlines.md): owner-paused; the licence
  decision remains a gate before adding Blargg-derived code. Its old patch
  number reservations predate Phase C; use the current patch README if resumed.
- Platform/device qualification above and the remaining audio/save-state/
  presentation backlog are tracked in [ROADMAP.md](ROADMAP.md). Do not infer
  device performance from this Mac's CPU measurements.

## Resume work

Read `AGENTS.md`, the owner's new request and the relevant task/evidence first.
Start from current `origin/main`; do not revive historical dispatch IDs or
assume old worktrees/build paths still exist. Reading this file does not launch
an implementation task. Model restrictions for high-resolution work and all
resource/CI rules remain in `AGENTS.md`.

Apply the current engine/core/UI stack with `tools/apply-engine-patches.sh`
(the single Python applicator snapshots dirty/untracked source before resets).
Keep the recorded submodule pins and project-owned patches; do not commit
patched submodule gitlinks. Maintenance/import/export and historical numbering
are documented in [the patch README](../patches/segagenesisrecomp/README.md).

```sh
flock ~/.cache/tg2-heavy.lock env JOBS=3 tools/build-linux.sh
flock ~/.cache/tg2-heavy.lock python3 tools/regression.py --uncapped
```

The regression tool requires Python 3.11+ and the local USA ROM; it compares
SFX/MUSIC/BOTH, options off/default on, live changes and SOUND-page hashes with
`tools/regression-golden.json`, streams/deletes WAVs, and checks the four
execution manifests. Do not re-record it to accept unexplained differences.
For focused HUD qualification, use `tools/verify_hud.py --uncapped` with Pillow
and its documented centered-reference recording step. Release-config evidence
and this Mac's probe workarounds are in the review reports.

For new high-resolution work, reuse valid evidence: short directed per-scale
checks, one long audit at the largest effective scale, weather/tunnel in one
scale unless a specific failure warrants more ([HIGHRES §13.4](HIGHRES.md#134-reproduction-and-reduced-validation-plan)).
Do not repeat the old full matrix automatically. For a requested visible launch,
unset `LNG_SCRIPT` and `LNG_TEST_HIDDEN`; setting either to `0` still hides it.

Evidence: [phase-a.md](reviews/phase-a.md), [phase-b.md](reviews/phase-b.md),
[overlay-footer.md](reviews/overlay-footer.md), [phase-c.md](reviews/phase-c.md),
[phase-d.md](reviews/phase-d.md), [closing.md](reviews/closing.md),
[engine-sound-load.md](reviews/engine-sound-load.md), plus the focused
HIGHRES/AUDIO/VALIDATION ledgers and task headers. Some ledger sections retain
older checkpoint wording; use the release/tag history and current task status
for completion state. Captures, dumps, WAVs, ROMs and generated C stay out of Git.
Historical removed-worktree recovery manifests are listed in the archived log.
