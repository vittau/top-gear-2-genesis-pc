/*
 * tg2_cheats.h — the CHEATS page of the in-game (Esc) menu.
 *
 * The page composes a championship state (country, race slot, difficulty,
 * money, parts and paints) and applies it through the same seven WRAM groups
 * the cartridge's password loader writes (docs/tasks/43-cheats-page.md). The
 * values are packed with a C port of the password codec so the page can show
 * the equivalent stock password as proof of the state.
 *
 * Nothing here runs unless the player presses APPLY CHEAT: with the page
 * unused the game stays byte-identical to stock.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct RecompRuntimeUiItem;

/* Sample tg2_race_in_progress() every frame. APPLY arms the next load
 * and also writes immediately outside a race. */
void tg2_cheats_frame_pre(int race_live);

/* Pre-instruction hooks at $001E58 and $001F1C install a pending
 * cheat immediately before the guest reads the race index. Returns 1 when the
 * stock instruction must be replaced, which is never the case here. */
int tg2_cheats_hook(uint32_t pc);

/* Rows appended after the game's option rows (section "CHEATS"). */
const struct RecompRuntimeUiItem *tg2_cheats_runtime_items(size_t *count);

/* Draft access for the runtime menu callbacks. Keys are "cheats.*". */
int tg2_cheats_runtime_get(const char *key, int *out);
int tg2_cheats_runtime_set(const char *key, int value);

/* ACTION row "cheats.apply". Returns 1 when handled, 2 when the engine must
 * ask for a second press and call again with confirmed = 1, 0 for a key that
 * is not ours. `*status`, when set, is shown in the menu footer. */
int tg2_cheats_runtime_action(const char *key, int confirmed,
                              const char **status);

/* Debug command (GEN_ENABLE_TRACE builds): draft, generated password and the
 * race index/descriptor the apply would write. Used by tools/cheats_probe.py. */
void tg2_cheats_command(int id, const char *json);

#ifdef __cplusplus
}
#endif
