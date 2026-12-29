# Task 43: CHEATS page in the in-game (Esc) menu

**Status: in progress (2026-12-08).** Owner request from 2026-11-07
([ROADMAP](../ROADMAP.md#cheats-page)): an easy page to pick the race and set
money and upgrades, built through the game's own password path. Read
`AGENTS.md`, the machine-resource rules and `docs/PASSWORDS.md` first. This is
game-specific work: no high-resolution (S3/S4) restriction applies.

## Goal

One page in the runtime (Esc) menu, **CHEATS**, where the player composes a
championship state and applies it at a safe point:

| Row | Values | Source |
|---|---|---|
| `COUNTRY` | the game's sixteen countries | password field `country` |
| `RACE` | the four tracks of that country, by the game's own name | base index `country*4 + slot` |
| `DIFFICULTY` | Amateur / Professional / Championship | password field `stage` |
| `MONEY P1`, `MONEY P2` | $0 … $1,023,000 | fields `money` / `field30` (10 bits, $1,000 units) |
| `CAR PARTS` | Stock / Level 1 / Level 2 / Level 3 for all eight parts | fields `u32`…`u50` |
| `PAINT P1`, `PAINT P2` | the eight stock paint choices | fields `u52` / `u54` |
| `APPLY CHEAT` | action, second press to confirm: arms the state | see below |

The applied values are exactly the ones a stock password would load, and the
page regenerates the equivalent password (kept in the log, see below) so the
state can be reproduced on real hardware. With the page unused, nothing about
the game changes: the picture, sound and RAM stay byte-identical to stock.

## Evidence already available

Nothing here needed new reverse engineering; all of it is recorded:

- **Loader `$023B50..$023BDE`** — disassembled for this task and matching
  `docs/PASSWORDS.md`: it writes seven groups into WRAM and returns.
  `A3` is `$FF8408`, so the `-$xxxx(a3)` displacements are:
  `$FF16BE` (word, country `<< 2`), `$FF189E` (word, two-player flag),
  `$FF2420` (word, difficulty), `$FF1B84` (word, P1 money),
  `$FF1B5E..$FF1B66` (9 bytes, P1 parts), `$FF1FDC` (word, P2 money),
  `$FF1FB6..$FF1FBE` (9 bytes, P2 parts). The record offsets it reads are
  `+$28` country, `+$2a` flag, `+$2c` stage, `+$2e` money, `+$30` P2 money,
  then the interleaved part words at `+$33/+$37/…` (P1) and `+$35/+$39/…` (P2).
- **Part-byte order** — `docs/PASSWORDS.md` maps the shop pages to those
  bytes: engine, wet tires, dry tires, gearbox, nitro, front armor, rear armor,
  side armor, paint.
- **Race index** — `$FF16BE` is the selected race index
  (`country == index >> 2`, `slot == index & 3`), and the top-level loop copies
  the race descriptor from the ROM table `$01B8E8 + index*4` into `$FF241C`
  (`docs/RAM_MAP.md`, task 25's selector in `tools/check_highres.py`).
- **Codec** — `tools/tg2_password.py` (salt key `$0239B2`, 80-bit permutation
  `$0239C2`, 15-bit checksum, field table) is the reference the C encoder must
  reproduce byte for byte.
- **Country and track names** — read off the game's own intro panels,
  `tools/tg2_qual_coverage.py` (`COUNTRIES`, `NAMES`).
- **Race-active predicate** — `tg2_race_tick_active()` (`game/tg2_race.h`)
  tells the host whether a race simulation is running.

## Design

### Where it lives

A new `CHEATS` section in the runtime menu, between `MODS` and `SAVE STATES`.
The rows are ordinary game-owned descriptors (`GameSpec.runtime_ui_items`), so
the launcher and the in-game menu keep one vocabulary. The launcher gets
nothing: this is a controller-reachable tool, not a preference, and nothing is
written to `settings.ini` — a cheat is one-shot, not durable state.

### Values and their encoding

The page keeps a host-side draft (`Tg2CheatDraft`): country, slot,
difficulty, both money fields, one parts level for all eight parts, both paint
choices. Nothing touches guest RAM until `APPLY CHEAT`.

The draft is packed with a C port of the codec, which yields the 16 password
symbols. The symbols are computed for two reasons: they are shown as the
result of the apply (proof the state is a legal cartridge state), and they let
the page be tested against `tools/tg2_password.py` without a recording.

### Apply: the loader, reimplemented natively

`APPLY CHEAT` writes the same seven groups the ROM loader writes, with the
same sizes, at the same addresses (`game/tg2_cheats.c`). For the selected slot
it writes the full race index `country*4 + slot` instead of the loader's
`country<<2`, and the matching descriptor into `$FF241C`, exactly as the
task-25 selector does; that is what makes races 2–4 reachable, which a password
cannot express. This is a faithful native rendition of a stock routine, not a
new game rule: no ROM behaviour is masked or corrected afterwards, and with
the page unused no code path runs.

The two-player flag (`$FF189E`) is deliberately **not** written: the setup
carousel already owns 1P/2P and the password route resets both cars
(`COUNTRY SELECT`). Writing it from a cheat page would silently change a
setting the player chose elsewhere; P2 money and paint stay available for the
2P case.

### Arming, and where it takes effect

`APPLY CHEAT` never refuses and never touches a race in progress. It **arms**
the draft:

- **Outside a race** (title, menus, car setup, shop) the state is also written
  immediately, so the shop and the setup screens show the new money and parts
  at once.
- **During a race** nothing is written; the running race is untouched.

Either way the armed state is installed at the **next race load**, by a
pre-instruction hook at the two places the game turns a race index into a race:

| Site | What the stock code does |
|---|---|
| `$001E58` | the player's game: `d0 = $FF16BE; lsl #2; $FF241C = table[$01B8E8 + d0]` |
| `$001F1C` | the attract/demo sequence, which picked its own index at `$001F12` and copies the descriptor at `$001F22` |

Both run after everything the setup and new-game paths write (`$0041AA` clears
the index for a new game, `$001EA0` advances it, `$00416E` sets it from the
country-select), so the armed value wins no matter how the player reached the
race. The hook writes the seven loader groups and returns 0, so the stock
instruction still runs and the game copies *our* descriptor: that is what makes
the chosen race actually load.

### UI details

- `APPLY CHEAT` is an ACTION row. The engine asks for a second press
  (`Press again to confirm`) before calling the game, so a slip cannot rewrite
  a championship. The footer then reports the armed state
  (`ARMED GERMANY 2 CHAMPIONSHIP`), and the row's help text says when it takes
  effect: at once in the menus, at the next race when armed during a race.
- The generated password goes to the log, not the footer: the shared menu's
  software bitmap font has no glyph for `\\` (nor `$`), and roughly a third of
  generated passwords contain one, so a footer rendering would silently show
  `?` inside a password the player is meant to copy. The `tg2_cheats` debug
  command exposes the same string for automated checks.
- `RACE` labels are the track names of the selected country and are refreshed
  when `COUNTRY` changes.
- Money uses sparse choices (`choice_values`) so the row shows exact amounts
  instead of a raw 0–1023 unit count.

### Engine seam (patch 0016)

The framework already delegates menu values to the game
(`GameSpec.runtime_ui_get/_set`) but has no equivalent for ACTION rows, so a
game cannot add one. Patch
`0016-add-game-owned-runtime-menu-actions.patch` adds
`GameSpec.runtime_ui_action(key, confirmed, &status)`, dispatched from the
runner's `run_action` after the standard keys, with the extra descriptor array
grown to 32 entries. Recorded in `patches/segagenesisrecomp/README.md`.

## Acceptance

- With the page unused: stock output unchanged — the Off/1× canonical frame
  hashes (`2A0B972960C5E325` frame 60, `1131D937D70234FD` frame 300) and the
  four execution manifests stay as before; no settings.ini key is added.
- The C encoder matches `tools/tg2_password.py` for the countries, stages,
  money values, part levels and paints the page can produce; a mismatch fails
  the check.
- Applying at the menus writes exactly the loader's seven groups; a read-back
  of `$FF16BE`, `$FF189E`, `$FF2420`, `$FF1B84`, `$FF1B5E..$FF1B66`,
  `$FF1FDC` and `$FF1FB6..$FF1FBE` matches the selected draft, and `$FF241C`
  matches the ROM descriptor for the chosen index.
- Arming during a live race changes no guest byte and installs at the next
  race load instead.
- Menu navigation stays controller-only: the section is reachable and every
  row is visited with D-pad/A in a headless probe, with `ui_rows` inventories
  from before and after.
- A cheat applied on the game's own menu survives into the race it starts: the
  race index, its ROM descriptor, the difficulty, both money words and both
  nine-byte part groups still hold the chosen values once a race picture is
  presented. Evidence: RAM read-back plus one presented screenshot.

## Out of scope

- The two-player flag (see above) and `COUNTRY SELECT`'s cash override.
- Cheats inside the game's own menus (the guest-side style) — the runtime menu
  is the cheap, controller-reachable surface the owner asked for.
- Persisting a cheat across launches, and any anti-cheat/completion bookkeeping:
  the championship continues with stock rules once applied.
- Sector/menu screens (task 17) and arbitrary car colours (roadmap).

## Validation plan

1. `flock ~/.cache/tg2-heavy.lock env JOBS=3 tools/build-linux.sh`.
2. Headless probe (`tools/cheats_probe.py`): boot, open the menu, walk to
   `CHEATS`, set country `Germany`, race `Bavaria`, `Championship`,
   `1,023,000` both players, parts `Level 3`, paints stock; apply with the two
   presses; read back every address above; compare the generated password with
   the Python codec; capture the page.
3. `--race`, `--countdown`, `--two-player`: APPLY now only arms during any race, with the RAM
   snapshot unchanged before and after.
4. `--hash-frames 60 --max-frames 400`: the canonical Off hashes.
5. `--start`: arm on the title screen, let the route start a race, and check
   the race loads the chosen index with the armed state.
4. Re-run the canonical Off hashes and the family regression tool when the
   change is proposed for `main`.

## State of the qualification (2026-12-08)

Verified, with the evidence named above:

- the page reaches the guest as exactly the loader's seven groups, byte for
  byte (`build/cheats/summary.json`);
- the C encoder reproduces `tools/tg2_password.py` exactly, including the
  15-bit checksum;
- **race selection works end to end.** With Germany / race 2 /
  Championship / 1,023,000 / level 3 armed on the title screen, the next race
  load logs `cheat installed at race load: index 21` and the race that starts
  holds `$FF16BE=0015`, `$FF241C=0001C82E` (the ROM descriptor for Ayers Rock's
  successor, Germany slot 2), `$FF2420=0002`, `$FF1B84=$FF1FDC=03FF` and
  `030303030303030300` / `...01` in the part bytes
  (`build/cheats-start/summary.json`, every `reached_*` check true);
- arming **during a race** changes no byte of that race and does not install
  early — the log shows `cheat armed` but no install
  (`build/cheats-race/summary.json`);
- the stock Off picture is unchanged (`[FBHASH]` frame 60
  `0x2A0B972960C5E325`, frame 300 `0x1131D937D70234FD`).

One caveat, recorded rather than hidden: `$FF189E` (1P/2P) is never written by
the page. The game sets it from the menu when no game is live, so a cheat that
lands in a race the game started as 2P keeps that mode; the money and part
fields for both players are still written.
