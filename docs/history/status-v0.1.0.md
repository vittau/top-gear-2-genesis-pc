## History: the road to v0.1.0

Kept as a record. Statuses below are as they were written (2026-11-06/07);
anything still open has moved to [ROADMAP.md](../ROADMAP.md).

### Priority: first playable release (owner, 2026-11-06)

The owner's priority is a first release (v0.1.0) that is playable and has no
major bugs. Release path:

1. **Done (313ae46):** BOTH via two chips and a second Z80 core (task 20b):
   music, engine, nitro and impacts all play.
2. **Done (tasks 22, 24, 25):** release qualification, 64/64 races driven to the
   finish with the release defaults (docs/VALIDATION.md). The tier-3 floor seeds,
   the weather margin smear, cross-session quickstates (patch 0018) and the
   skipped scene init at `$650C` (core-0004 exact stack delta) are fixed. Not
   driven live: a 2P race.
   **In progress (task 26, `tg2-playtest-fix`):** owner playtest of e586c00.
   RACE SOUND page empty and then garbled; P2 cannot press Start (P2 device 0
   by default); the feedback replay diverges at execution 0; `[DUAL-DBG]` log
   noise. After it merges: a play build for the owner, then step 4.
3. Task 21 (crop + HUD Edges fix) merged 2026-11-06. README screenshots refreshed without bands (2026-11-07).
4. CI `platforms=all` dry run → owner playtest of the candidate, **including on his Steam Deck** (the AppImage from the dry-run artifacts; controller only, Game Mode) → tag
   `v0.1.0` with the owner's go-ahead → the owner publishes the draft and
   submits to Quiver.

Release bugs from owner playtests (2026-11-07):
- **Fixed:** with BOTH persisted in `settings.ini`, the music was silent from
  boot (patch 0011 released the Z80 from BUSREQ while routing, so the music
  mailbox could be read mid-write). BUSREQ now halts the Z80 in BOTH too;
  `tools/verify_both_boot.py` boots BOTH/MUSIC/SFX from a clean settings dir and
  requires the title/menu music to correlate >= 0.99 (0.9952 both vs music).
- **Fixed (task 22):** the tier-3 floor ran `$00E46C` / `$00445A` in real play
  (discovery seeds).
- **Fixed (task 22):** rain/snow particles smeared into long lines across the
  widescreen margins.
- **Fixed (task 24, 33f4c5e):** from Greece onward a scene-init continuation at
  `$650C` was skipped (the stack delta missed `add.w (sp)+,d0`, so a plain
  RTS read as a jump target). Patch `core-0004`, `tools/check_stack_delta.py`.
- **Fixed (3a92c4f):** "Internal resolution" did nothing visible for TG2,
  because the game renders through its own `GameVideo` at native resolution.
  Patch 0017 hides the row; high-resolution rendering may bring it back.
- **Fixed (2e42151):** with the HUD at edges, the overtake popup ("18TH"
  rising over the car) was carried to the right edge with the right cluster.
  Only the cluster columns move now.
- **Fixed (task 25):** loading a save state in a race froze it at "GO!" in a
  fresh process (picture static, guest clock still running). Cause: the save
  interrupted an arbitrary instruction and TG2 has no shared WaitForVint park,
  so the loader restored the CPU inside the new process's boot chain. Engine
  patch 0018 + `game/tg2_spec.c` now park quickstates at a declared per-frame
  boundary and resume the game fiber at that boundary; races and the title/main
  menu resume live, screens without a declared loop refuse the save with a
  clear message. Same-process rewind still works.
- **Fixed (2026-11-07, owner playtest on macOS):** a race loaded from a save
  state ended and went back to the main menu instead of the results and the
  next race, even when the player qualified. Cause: the load restarted the race
  loop with a reset stack, and when it returned the engine fell back to the
  top-level loop (`$001E18`, title) instead of the race's caller (`$001E82`,
  results, qualification and race index + 1). Engine patch 0021 keeps the
  restored stack and continues the guest's return addresses; `$001E82` and
  `$001E1E` are seeded entries. Evidence in VALIDATION.md, "Quickstate resume
  continues the guest's callers".
- **Fixed (patches 0022, 0023):** saving gave no feedback the player could
  see (only the window title). Notices are now drawn in the picture, top
  left, e.g. "STATE SAVED TO SLOT 1", plus the load and refusal messages.
- Added for the owner (patch 0016): P freezes the frame without the game's
  PAUSE screen and pauses audio output (screenshot mode); P or Esc resumes.

### Last in-progress table (2026-11-06)

| Task | Worktree | State |
|---|---|---|
| 20b BOTH: second Z80 core for the race SFX image | `tg2-both-dualchip` | **Done.** Patch 0014 runs a second Z80 core (own 8 KB RAM/bank/BUSREQ/reset) only in BOTH; the 68K upload and the PCM command ports are routed to it, so the music driver is untouched. Chip B = 68K engine + SFX PCM, matching SOUND EFFECTS at corr 0.9947; engine, nitro (cmd 4) and impacts (cmd 2/5/7) present; BOTH mix = A+B exactly; 0 pops/dropouts offline and on the null sink; p95 68.9%. |

### Questions for the owner (2026-11-06)

0. ~~CI minutes~~ Resolved 2026-11-06: the repo is now **public** (unlimited Actions minutes on standard runners). The CI budget policy stays: manual (Linux by default) or `v*` tags only.

1. Is the 50 ms display latency of 60 fps acceptable on the controller?
2. Does BOTH sound acceptable on real speakers? Music notes can be stolen
   by SFX. If not, the next step is a second virtual sound chip just for
   SFX.
3. ~~Is the music tempo steady now?~~ Answered 2026-11-06: no, it's broken (pops, dropouts). See task 15.
4. Previously: Play `~/Games/TG2-play-c27839b/TG2Recomp`, a release-config build of main with every overnight fix.

### Other notes

- Task 22 found that the password `stage` field is the **difficulty**, not a race selector. The game has 64 races (16 countries × 4); task 25 qualified the last 19 by selecting the race index on the game-setup screen, so **all 64 races are driven to the finish**.
- Quiver Launcher listing: the owner submits the project after the first real release (v0.1.0) exists, so
  Quiver can review it. Window screenshot for the form: `~/Pictures/tg2-quiver-screenshot.png` (outside git).
- First public release: the owner decides when to make the repo public.
  Done on 2026-11-06: history rewritten to the noreply e-mail, PolyForm NC license, public README; the repo is now public. `vittau/top-gear-2-private-inputs` must stay private forever.
