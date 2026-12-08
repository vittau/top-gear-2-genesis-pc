/*
 * tg2_cheats.c — the CHEATS page of the in-game (Esc) menu.
 *
 * The page keeps a host-side draft. APPLY CHEAT writes the same seven WRAM
 * groups the cartridge's password loader ($023B50..$023BDE) writes, with the
 * selected race slot folded into the index the top-level loop reads. The
 * password is regenerated in C from the same tables as tools/tg2_password.py
 * so the page can show the equivalent stock password.
 *
 * Evidence and design: docs/tasks/43-cheats-page.md, docs/PASSWORDS.md and
 * docs/RAM_MAP.md (password work area and selected race index).
 */
#include "tg2_cheats.h"
#include "tg2_memory.h"
#include "tg2_race.h"
#include "recomp_runtime_ui.h"
#include "cmd_server.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

/* ── Guest addresses (docs/RAM_MAP.md, loader $023B50) ───────────────────── */
enum {
    RAM_RACE_INDEX   = 0xFF16BEu,  /* word: country == index >> 2, slot == index & 3 */
    RAM_RACE_DESC    = 0xFF241Cu,  /* long: descriptor from ROM table $01B8E8     */
    RAM_TWO_PLAYERS  = 0xFF189Eu,  /* word: password flag, written by the loader  */
    RAM_DIFFICULTY   = 0xFF2420u,  /* word: password stage                        */
    RAM_MONEY_P1     = 0xFF1B84u,  /* word: money in $1,000 units                 */
    RAM_MONEY_P2     = 0xFF1FDCu,  /* word: player-2 money, same units            */
    RAM_PARTS_P1     = 0xFF1B5Eu,  /* 9 bytes: 8 parts + paint                    */
    RAM_PARTS_P2     = 0xFF1FB6u,  /* 9 bytes: 8 parts + paint                    */
    ROM_RACE_TABLE   = 0x01B8E8u   /* long per race index, copied to RAM_RACE_DESC*/
};

/* ── Password codec (port of tools/tg2_password.py) ─────────────────────────
 * Symbols are salted 5-bit values; the 80-bit block is the plaintext record
 * un-permuted with the table at ROM $0239C2. The 15-bit additive checksum
 * lives in stream bits 0..6 (low) and 72..79 (high). */
static const char s_alphabet[] = "BCDFGHJKLNPQSTVYZ123456789[]?\\#%";
static const unsigned char s_key[16] = {
    'g','n','a','r','r','e','K','d','a','e','h','r','o','t','o','M'
};
static const unsigned char s_perm[80] = {
    0x44,0x25,0x1C,0x3F,0x4A,0x0C,0x31,0x37,0x05,0x01,0x09,0x0D,0x34,0x1A,0x08,0x0B,
    0x07,0x0E,0x47,0x02,0x29,0x11,0x17,0x10,0x18,0x15,0x4E,0x00,0x19,0x0A,0x1B,0x48,
    0x0F,0x14,0x1E,0x12,0x1F,0x3E,0x20,0x22,0x16,0x24,0x49,0x21,0x03,0x26,0x2E,0x23,
    0x2A,0x28,0x4F,0x2C,0x35,0x2F,0x04,0x2D,0x36,0x32,0x40,0x38,0x4D,0x45,0x3B,0x4C,
    0x30,0x3A,0x3D,0x33,0x41,0x3C,0x06,0x46,0x2B,0x4B,0x43,0x42,0x1D,0x13,0x39,0x27
};

enum {
    F_FLAG, F_COUNTRY, F_STAGE, F_MONEY, F_MONEY2,
    F_ENGINE1, F_ENGINE2, F_WET1, F_WET2, F_DRY1, F_DRY2,
    F_GEAR1, F_GEAR2, F_NITRO1, F_NITRO2, F_FRONT1, F_FRONT2,
    F_REAR1, F_REAR2, F_SIDE1, F_SIDE2, F_PAINT1, F_PAINT2,
    F_COUNT
};
typedef struct { unsigned char bit, width; } Tg2CheatField;
static const Tg2CheatField s_fields[F_COUNT] = {
    {7,1},{8,4},{12,2},{14,10},{24,10},
    {34,2},{36,2},{38,2},{40,2},{42,2},{44,2},
    {46,2},{48,2},{50,2},{52,2},{54,2},{56,2},
    {58,2},{60,2},{62,2},{64,2},{66,3},{69,3}
};

static void put_bits(unsigned char *buf, int bit, int width, unsigned value)
{
    for (int i = 0; i < width; ++i)
        if ((value >> (width - 1 - i)) & 1u)
            buf[(bit + i) >> 3] |= (unsigned char)(0x80u >> ((bit + i) & 7));
}
static unsigned get_bits(const unsigned char *buf, int bit, int width)
{
    unsigned v = 0;
    for (int i = 0; i < width; ++i) {
        v <<= 1;
        v |= (buf[(bit + i) >> 3] >> (7 - ((bit + i) & 7))) & 1u;
    }
    return v;
}

/* ── Draft ───────────────────────────────────────────────────────────────── */
static int s_country, s_slot, s_difficulty;
static int s_money, s_money2;          /* $1,000 units, 0..1023 */
static int s_parts = 3, s_paint, s_paint2 = 1;
static int s_race_live;                /* sampled by tg2_cheats_frame_pre */
static char s_password[17];
/* An applied cheat stays armed until the next race load. The setup and
 * new-game paths re-create the car, so the values are re-installed at
 * $001E58, immediately before the game reads the race index and copies the
 * descriptor. */
static int s_pending;

/* The game's sixteen countries and its own track names (docs/tasks/43, read
 * off each race's intro panel: tools/tg2_qual_coverage.py). */
static const char *const s_country_names[16] = {
    "Australasia", "Britain", "Canada", "Egypt", "France", "Germany",
    "Greece", "India", "Ireland", "Italy", "Japan", "Scandinavia",
    "South America", "Spain", "Switzerland", "U.S.A."
};
static const char *const s_track_names[16][4] = {
    {"Auckland", "Ayers Rock", "Canterbury Plains", "Sydney"},
    {"Loch Ness", "London", "Sheffield", "Stonehenge"},
    {"Banff", "Niagara", "Toronto", "Vancouver"},
    {"Abu Simbel", "Aswan", "Cairo", "Hush Sitton"},
    {"Bordeaux", "Monaco", "Nice", "Paris"},
    {"Bavaria", "Cologne", "Frankfurt", "Munich"},
    {"Athens", "Meteora", "Mykanos", "Santorini"},
    {"Amber Port", "Bombay", "Delhi", "Taj Mahal"},
    {"Dublin", "Galway", "Killarney", "Limerick"},
    {"Florence", "Pisa", "Rome", "Sicily"},
    {"Hiroshima", "Kyoto", "Tokyo", "Yokohama"},
    {"Copenhagen", "Helsinki", "Reykjavik", "Stockholm"},
    {"Chile", "Mexico", "Peru", "Brazil"},
    {"Andalusia", "Barcelona", "Madrid", "Seville"},
    {"Geneva", "Grindelwald", "Lucerne", "Zurich"},
    {"Las Vegas", "Los Angeles", "New York", "San Francisco"}
};

static const char *const s_difficulty_names[3] = {
    "Amateur", "Professional", "Championship"
};
static const char *const s_paint_names[8] = {
    "Red", "Blue", "White", "Yellow", "Green", "Black", "Light blue", "Purple"
};
static const int s_money_values[6] = { 0, 100, 250, 500, 750, 1023 };
/* No currency symbol: the shared menu font has no '$' glyph and renders it
 * as '?'. The row description says these values are money. */
static const char *const s_money_names[6] = {
    "0", "100,000", "250,000", "500,000", "750,000", "1,023,000"
};
static const char *const s_parts_names[4] = {
    "Stock", "Level 1", "Level 2", "Level 3"
};

static char s_slot_text[4][40];
static const char *s_slot_choices[4] = {
    s_slot_text[0], s_slot_text[1], s_slot_text[2], s_slot_text[3]
};
static void refresh_slots(void)
{
    if (s_country < 0 || s_country > 15) s_country = 0;
    for (int i = 0; i < 4; ++i)
        snprintf(s_slot_text[i], sizeof s_slot_text[i], "%d %s",
                 i + 1, s_track_names[s_country][i]);
}

/* The eight part fields in loader byte order, per player. The ninth byte of
 * each group is the paint choice. */
static int part_field_index(int player, int part)
{
    static const int p1[8] = { F_ENGINE1, F_WET1, F_DRY1, F_GEAR1,
                               F_NITRO1, F_FRONT1, F_REAR1, F_SIDE1 };
    static const int p2[8] = { F_ENGINE2, F_WET2, F_DRY2, F_GEAR2,
                               F_NITRO2, F_FRONT2, F_REAR2, F_SIDE2 };
    return player ? p2[part] : p1[part];
}

/* Build the 16-symbol password for the current draft. */
static void build_password(void)
{
    unsigned v[F_COUNT];
    memset(v, 0, sizeof v);
    v[F_FLAG] = 0;                     /* the setup screen owns 1P/2P     */
    v[F_COUNTRY] = (unsigned)s_country;
    v[F_STAGE] = (unsigned)s_difficulty;
    v[F_MONEY] = (unsigned)s_money;
    v[F_MONEY2] = (unsigned)s_money2;
    for (int i = 0; i < 8; ++i) {
        v[part_field_index(0, i)] = (unsigned)s_parts;
        v[part_field_index(1, i)] = (unsigned)s_parts;
    }
    v[F_PAINT1] = (unsigned)s_paint;
    v[F_PAINT2] = (unsigned)s_paint2;

    unsigned sum = 0;
    for (int i = 0; i < F_COUNT; ++i) sum += v[i];

    unsigned char plain[10], cipher[10];
    memset(plain, 0, sizeof plain);
    memset(cipher, 0, sizeof cipher);
    put_bits(plain, 0, 7, sum & 0x7Fu);
    put_bits(plain, 72, 8, (sum >> 7) & 0xFFu);
    for (int i = 0; i < F_COUNT; ++i)
        put_bits(plain, s_fields[i].bit, s_fields[i].width, v[i]);
    for (int i = 0; i < 80; ++i)
        if (get_bits(plain, i, 1))
            cipher[s_perm[i] >> 3] |= (unsigned char)(0x80u >> (s_perm[i] & 7));
    for (int i = 0; i < 16; ++i) {
        unsigned code = (get_bits(cipher, i * 5, 5) + s_key[i]) & 0x1Fu;
        s_password[i] = s_alphabet[code];
    }
    s_password[16] = '\0';
}

/* ── Guest writes (the loader's seven groups) ────────────────────────────── */
static void ram_write8(unsigned address, unsigned value)
{
    g_ram[(uint16_t)(address & 0xFFFFu)] = (unsigned char)value;
}
static void ram_write16(unsigned address, unsigned value)
{
    ram_write8(address, value >> 8);
    ram_write8(address + 1u, value & 0xFFu);
}
static void ram_write32(unsigned address, unsigned value)
{
    ram_write16(address, value >> 16);
    ram_write16(address + 2u, value & 0xFFFFu);
}

static void write_parts(unsigned base, int player, int paint)
{
    for (int i = 0; i < 8; ++i)
        ram_write8(base + (unsigned)i, (unsigned)s_parts);
    ram_write8(base + 8u, (unsigned)paint);
}

/* The whole applied state, written in the loader's seven groups. */
static void write_state(void)
{
    int index = s_country * 4 + s_slot;
    ram_write16(RAM_RACE_INDEX, (unsigned)index);
    ram_write32(RAM_RACE_DESC, tg2_mem32(ROM_RACE_TABLE + (unsigned)index * 4));
    ram_write16(RAM_DIFFICULTY, (unsigned)s_difficulty);
    ram_write16(RAM_MONEY_P1, (unsigned)s_money);
    write_parts(RAM_PARTS_P1, 0, s_paint);
    ram_write16(RAM_MONEY_P2, (unsigned)s_money2);
    write_parts(RAM_PARTS_P2, 1, s_paint2);
    /* RAM_TWO_PLAYERS is intentionally untouched: the setup carousel owns
     * the 1P/2P choice (docs/tasks/43-cheats-page.md). */
}

static int apply(void)
{
    /* Arm first, always: the hook installs the state at the next race load,
     * so arming during a race is safe and the menu never has to refuse.
     * Outside a race the state is also written immediately, so the shop and
     * the setup screens show it right away. */
    s_pending = 1;
    if (!s_race_live) write_state();

    build_password();
    fprintf(stderr, "[tg2] cheat armed: country %d slot %d stage %d "
                    "money %d/%d parts %d password %s\n",
            s_country, s_slot, s_difficulty, s_money, s_money2, s_parts,
            s_password);
    return 1;
}

/* What the footer reports. The generated password goes to the log instead:
 * the shared menu's software bitmap font has no glyph for '\\' (or '$'), and
 * a password with those symbols would be shown with '?' in its place. */
static const char *applied_status(void)
{
    static char text[64];
    snprintf(text, sizeof text, "ARMED %s %d %s",
             s_country_names[s_country], s_slot + 1,
             s_difficulty_names[s_difficulty]);
    return text;
}

/* ── Runtime menu rows ───────────────────────────────────────────────────── */
static RecompRuntimeUiItem s_items[9];
static int s_items_ready;

static void item(RecompRuntimeUiItem *it, const char *key, const char *label,
                 const char *description, RecompRuntimeUiItemType type,
                 const char *const *choices, size_t count)
{
    memset(it, 0, sizeof *it);
    it->key = key;
    it->section = "CHEATS";
    it->label = label;
    it->description = description;
    it->type = type;
    it->choices = choices;
    it->choice_count = count;
    it->maximum = count ? (int)count - 1 : 1;
    it->step = 1;
}

const struct RecompRuntimeUiItem *tg2_cheats_runtime_items(size_t *count)
{
    if (!s_items_ready) {
        refresh_slots();
        build_password();
        item(&s_items[0], "cheats.country", "Country",
             "The country the championship resumes in. The next race loads "
             "that country's first track unless RACE picks another.",
             RECOMP_RUNTIME_UI_CHOICE, s_country_names, 16);
        item(&s_items[1], "cheats.race", "Race",
             "Which of the country's four tracks the next race loads. A stock "
             "password cannot express this; the cartridge would start at the "
             "country's first track.",
             RECOMP_RUNTIME_UI_CHOICE, s_slot_choices, 4);
        item(&s_items[2], "cheats.difficulty", "Difficulty",
             "Amateur, Professional or Championship. Difficulty is the "
             "password's stage field, not the race number.",
             RECOMP_RUNTIME_UI_CHOICE, s_difficulty_names, 3);
        item(&s_items[3], "cheats.money", "Money P1",
             "Player 1 money. The cartridge stores it in $1,000 units, so "
             "$1,023,000 is the largest balance a password can carry.",
             RECOMP_RUNTIME_UI_CHOICE, s_money_names, 6);
        s_items[3].choice_values = s_money_values;
        item(&s_items[4], "cheats.money2", "Money P2",
             "Player 2 money, in the same $1,000 units. Used by split-screen "
             "races.",
             RECOMP_RUNTIME_UI_CHOICE, s_money_names, 6);
        s_items[4].choice_values = s_money_values;
        item(&s_items[5], "cheats.parts", "Car parts",
             "Level for all eight parts at once (engine, wet and dry tires, "
             "gearbox, nitro, front/rear/side armor). 3 is the best tier.",
             RECOMP_RUNTIME_UI_CHOICE, s_parts_names, 4);
        item(&s_items[6], "cheats.paint", "Paint P1",
             "Player 1 paint choice, the cartridge's own eight swatches.",
             RECOMP_RUNTIME_UI_CHOICE, s_paint_names, 8);
        item(&s_items[7], "cheats.paint2", "Paint P2",
             "Player 2 paint choice.",
             RECOMP_RUNTIME_UI_CHOICE, s_paint_names, 8);
        item(&s_items[8], "cheats.apply", "APPLY CHEAT",
             "Arms this state for the next race. In the menus (title, setup, "
             "shop) it also applies at once, so the shop already shows the new "
             "money and parts. Arming during a race changes nothing until the "
             "next race starts. The race you pick is the one the game loads. "
             "Press twice.",
             RECOMP_RUNTIME_UI_ACTION, NULL, 0);
        s_items_ready = 1;
    }
    if (count) *count = sizeof s_items / sizeof s_items[0];
    return s_items;
}

int tg2_cheats_runtime_get(const char *key, int *out)
{
    if (!key || !out) return 0;
    if (!strcmp(key, "cheats.country")) *out = s_country;
    else if (!strcmp(key, "cheats.race")) *out = s_slot;
    else if (!strcmp(key, "cheats.difficulty")) *out = s_difficulty;
    else if (!strcmp(key, "cheats.money")) *out = s_money;
    else if (!strcmp(key, "cheats.money2")) *out = s_money2;
    else if (!strcmp(key, "cheats.parts")) *out = s_parts;
    else if (!strcmp(key, "cheats.paint")) *out = s_paint;
    else if (!strcmp(key, "cheats.paint2")) *out = s_paint2;
    else return 0;
    return 1;
}

int tg2_cheats_runtime_set(const char *key, int value)
{
    if (!key) return 0;
    if (!strcmp(key, "cheats.country")) {
        if (value < 0 || value > 15) return 0;
        s_country = value;
        refresh_slots();
    } else if (!strcmp(key, "cheats.race")) {
        if (value < 0 || value > 3) return 0;
        s_slot = value;
    } else if (!strcmp(key, "cheats.difficulty")) {
        if (value < 0 || value > 2) return 0;
        s_difficulty = value;
    } else if (!strcmp(key, "cheats.money")) {
        if (value < 0 || value > 1023) return 0;
        s_money = value;
    } else if (!strcmp(key, "cheats.money2")) {
        if (value < 0 || value > 1023) return 0;
        s_money2 = value;
    } else if (!strcmp(key, "cheats.parts")) {
        if (value < 0 || value > 3) return 0;
        s_parts = value;
    } else if (!strcmp(key, "cheats.paint")) {
        if (value < 0 || value > 7) return 0;
        s_paint = value;
    } else if (!strcmp(key, "cheats.paint2")) {
        if (value < 0 || value > 7) return 0;
        s_paint2 = value;
    } else {
        return 0;
    }
    build_password();
    return 1;
}

int tg2_cheats_runtime_action(const char *key, int confirmed,
                              const char **status)
{
    if (!key || strcmp(key, "cheats.apply")) return 0;
    if (!confirmed) return 2;          /* engine asks for the second press */
    apply();
    if (status) *status = applied_status();
    return 1;
}

/* Pre-instruction hooks at the two race loaders (game.toml). Returning 0 lets
 * the stock instruction run, so this only supplies the state the guest is about
 * to read: the next two instructions copy the descriptor for OUR index out of
 * $01B8E8.
 *   $001E58  the player's game: index -> d0 -> descriptor -> $FF241C
 *   $001F1C  the attract/demo sequence, which had picked its own index at
 *            $001F12 and copies at $001F22
 * Both are after everything the setup and new-game paths write, so a cheat
 * armed mid-race or on the title screen is honoured by the next race either
 * way. */
int tg2_cheats_hook(uint32_t pc)
{
    if ((pc != 0x001E58u && pc != 0x001F1Cu) || !s_pending) return 0;
    s_pending = 0;
    write_state();
    fprintf(stderr, "[tg2] cheat installed at race load: index %d (country %d "
                    "slot %d stage %d money %d/%d parts %d)\n",
            s_country * 4 + s_slot, s_country, s_slot + 1, s_difficulty,
            s_money, s_money2, s_parts);
    return 0;
}

void tg2_cheats_frame_pre(int race_live)
{
    if (race_live) s_race_live = 1;
    else s_race_live = 0;
}

/* ── Diagnostics (GEN_ENABLE_TRACE builds) ───────────────────────────────── */
/* Small JSON helpers: the probe arms a state without opening the menu, which
 * is what makes renderer reproductions deterministic (no menu swallowing the
 * scripted pad presses). */
static int json_int(const char *json, const char *key, int fallback)
{
    if (!json) return fallback;
    char pattern[48];
    snprintf(pattern, sizeof pattern, "\"%s\"", key);
    const char *p = strstr(json, pattern);
    if (!p || !(p = strchr(p, ':'))) return fallback;
    return (int)strtol(p + 1, NULL, 10);
}
static int json_word(const char *json, const char *key, char *out, size_t size)
{
    if (!json || !out || size < 2) return 0;
    char pattern[48];
    snprintf(pattern, sizeof pattern, "\"%s\"", key);
    const char *p = strstr(json, pattern);
    if (!p || !(p = strchr(p, ':'))) return 0;
    ++p;
    while (*p == ' ' || *p == '\t' || *p == '"') ++p;
    size_t n = 0;
    while (*p && *p != '"' && n + 1 < size) out[n++] = *p++;
    out[n] = '\0';
    return n != 0;
}

void tg2_cheats_command(int id, const char *json)
{
    char action[24] = "";
    json_word(json, "action", action, sizeof action);
    if (!strcmp(action, "arm")) {
        /* Trace-only reproduction hook: the same path APPLY CHEAT takes. */
        s_country = json_int(json, "country", s_country);
        s_slot = json_int(json, "slot", s_slot);
        s_difficulty = json_int(json, "stage", s_difficulty);
        s_money = json_int(json, "money", s_money);
        s_money2 = json_int(json, "money2", s_money2);
        s_parts = json_int(json, "parts", s_parts);
        s_paint = json_int(json, "paint", s_paint);
        s_paint2 = json_int(json, "paint2", s_paint2);
        refresh_slots();
        apply();
    }
    build_password();
    int index = s_country * 4 + s_slot;
    /* The password alphabet contains '\\' and the JSON reply needs it escaped. */
    char escaped[sizeof s_password * 2 + 1];
    size_t n = 0;
    for (size_t i = 0; s_password[i] && n + 2 < sizeof escaped; ++i) {
        if (s_password[i] == '\\' || s_password[i] == '"')
            escaped[n++] = '\\';
        escaped[n++] = s_password[i];
    }
    escaped[n] = '\0';
    char out[512];
    snprintf(out, sizeof out,
             "{\"id\":%d,\"ok\":true,\"country\":%d,\"slot\":%d,"
             "\"difficulty\":%d,\"money\":%d,\"money2\":%d,\"parts\":%d,"
             "\"paint\":%d,\"paint2\":%d,\"race_live\":%d,\"index\":%d,"
             "\"descriptor\":%u,\"password\":\"%s\"}",
             id, s_country, s_slot, s_difficulty, s_money, s_money2, s_parts,
             s_paint, s_paint2, s_race_live, index,
             tg2_mem32(ROM_RACE_TABLE + (unsigned)index * 4), escaped);
    cmd_send_response(out);
}
