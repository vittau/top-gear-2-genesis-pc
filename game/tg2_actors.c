/* tg2_actors.c — read-only actor (scenery/vehicle) snapshots for the N x
 * renderer (docs/HIGHRES.md §3, §14). Every hook here only reads registers,
 * work RAM and ROM at audited instruction boundaries; nothing is written back
 * to the guest. */
#include "tg2_actors.h"
#include "tg2_cars.h"
#include "genesis_runtime.h"
#include "tg2_memory.h"
#include "tg2_highres.h"
#include "video/genesis_vdp.h"
#include "video/genesis_dac.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int valid_pointer(unsigned a) {
    a &= 0xFFFFFF;
    return a && !(a & 1) && (a < 0x100000 || a >= 0xFF0000);
}

/* Projection state latched right after the game's own `swap d1`
 * ($B42C interpolated path, $B4D4 depth-table path). The swap leaves the
 * discarded 16-bit fraction of the projected X in the register's upper word;
 * the interpolated path also leaves the Y fraction in D2's upper word. */
typedef struct {
    int path;                 /* 0 none, 1 interpolated, 2 depth table */
    unsigned d1, d2, d3, d4, depth2, type_in, record;
    unsigned fraction;
    int lateral;
} Projection;
static Projection pending;
#ifdef GEN_ENABLE_TRACE
static struct {
    uint64_t actors, native, fallbacks, positions, palettes, priorities;
    uint64_t kinds[256], reasons[8];
    double floor_error;
} totals;

#endif
#ifdef GEN_ENABLE_TRACE
/* ---- LOD evidence log (TG2_ACTOR_LOG=path), qualification only ---------- */
static FILE *log_file;
static int log_checked;
static uint64_t log_frame;
enum { DEFS = 96 };
static struct { unsigned record, art, map; } defs[DEFS];
static unsigned def_count;
static unsigned table_sum[2], table_ptr[2];
static FILE *evidence(void) {
    if (!log_checked) {
        const char *path = getenv("TG2_ACTOR_LOG");
        log_checked = 1;
        if (path && *path)
            log_file = fopen(path, "w");
    }
    return log_file;
}
int tg2_actors_logging(void) { return evidence() != NULL; }
static void log_tables(FILE *f) {
    static const unsigned slots[2] = {0x2222, 0x2226};
    for (int t = 0; t < 2; ++t) {
        unsigned ptr = (tg2_ram16(slots[t]) << 16) | tg2_ram16(slots[t] + 2), sum = 0;
        if (!valid_pointer(ptr))
            continue;
        for (unsigned i = 0; i < 96; ++i)
            sum = sum * 31 + tg2_mem16(ptr + i * 2);
        if (ptr == table_ptr[t] && sum == table_sum[t])
            continue;
        table_ptr[t] = ptr;
        table_sum[t] = sum;
        fprintf(f, "T,%llu,%d,%06X", (unsigned long long)log_frame, t, ptr & 0xFFFFFF);
        for (unsigned i = 0; i < 96; ++i)
            fprintf(f, ",%d", (int16_t)tg2_mem16(ptr + i * 2));
        fputc('\n', f);
    }
}
static void log_definition(FILE *f, unsigned record) {
    unsigned art = tg2_mem32(record), map = tg2_mem32(record + 4);
    for (unsigned i = 0; i < def_count; ++i)
        if (defs[i].record == record && defs[i].art == art && defs[i].map == map)
            return;
    if (def_count == DEFS)
        return;
    defs[def_count].record = record;
    defs[def_count].art = art;
    defs[def_count++].map = map;
    fprintf(f, "D,%llu,%06X,%06X,%06X,%04X\n", (unsigned long long)log_frame,
            record & 0xFFFFFF, art & 0xFFFFFF, map & 0xFFFFFF, tg2_mem16(record + 8));
    if (!valid_pointer(art) || !valid_pointer(map))
        return;
    for (unsigned m = 0; m < 40; ++m) {
        unsigned h = tg2_mem32(map + m * 4);
        if (!valid_pointer(h))
            continue;
        fprintf(f, "M,%06X,%u,%06X", record & 0xFFFFFF, m, h & 0xFFFFFF);
        for (int n = 0; n < 12; ++n, h += 10) {
            unsigned set = tg2_mem16(h), list = art + 8 + set;
            unsigned count = tg2_mem16(list), p = (tg2_mem32(list + 2) + art) & 0xFFFFFF;
            int minx = 9999, miny = 9999, maxx = -9999, maxy = -9999;
            unsigned lo = 0xFFFF, hi = 0;
            if (count > 128) {
                fprintf(f, ",bad");
                break;
            }
            for (unsigned i = 0; i < count; ++i, p += 8) {
                unsigned sz = tg2_mem16(p + 2) >> 8, tile = tg2_mem16(p + 4) & 2047;
                int pw = (((sz >> 2) & 3) + 1) * 8, ph = ((sz & 3) + 1) * 8;
                int px = (int16_t)tg2_mem16(p + 6), py = (int16_t)tg2_mem16(p);
                if (px < minx) minx = px;
                if (py < miny) miny = py;
                if (px + pw > maxx) maxx = px + pw;
                if (py + ph > maxy) maxy = py + ph;
                if (tile < lo) lo = tile;
                if (tile + (unsigned)(pw * ph / 64) - 1 > hi) hi = tile + (unsigned)(pw * ph / 64) - 1;
            }
            fprintf(f, ",%u:%d:%d:%04X:%u:%d:%d:%d:%d:%u:%u", set, (int16_t)tg2_mem16(h + 2),
                    (int16_t)tg2_mem16(h + 4), tg2_mem16(h + 6), count, minx, miny, maxx, maxy, lo, hi);
            if (tg2_mem16(h + 8) == 0x8888)
                break;
        }
        fputc('\n', f);
    }
}

#endif
void tg2_actors_frame(uint64_t frame) {
#ifdef GEN_ENABLE_TRACE
    log_frame = frame;
#else
    (void)frame;
#endif
}
#ifndef GEN_ENABLE_TRACE
int tg2_actors_logging(void) { return 0; }
#endif
void tg2_actors_reset(void) {
    pending.path = 0;
#ifdef GEN_ENABLE_TRACE
    memset(&totals,0,sizeof totals);
#endif
    tg2_actors_prepare(NULL,NULL);
#ifdef GEN_ENABLE_TRACE
    def_count = 0;
    table_ptr[0] = table_ptr[1] = 0;
#endif
}
static void evidence_hook(uint32_t pc) {
    if (tg2_ram16(0x189E))
        return; /* 2P split-screen stays native */
    if (pc == 0xB314) {
        pending.path = 0;
        pending.fraction = g_cpu.D[2] & 65535;
        pending.lateral = (int16_t)g_cpu.D[1];
    } else if (pc == 0xB42E || pc == 0xB4D6) {
        pending.path = pc == 0xB42E ? 1 : 2;
        pending.d1 = g_cpu.D[1];
        pending.d2 = g_cpu.D[2];
        pending.d3 = g_cpu.D[3];
        pending.d4 = g_cpu.D[4];
        pending.depth2 = g_cpu.D[0] & 65535;
        pending.type_in = g_cpu.D[7] & 65535;
        pending.record = g_cpu.A[1] & 0xFFFFFF;
#ifdef GEN_ENABLE_TRACE
    } else if (pc == 0xB584) {
        FILE *f = evidence();
        unsigned record = g_cpu.A[1] & 0xFFFFFF;
        int path = pending.path;
        if (path && (pending.record != record ||
                     ((pending.d1 ^ g_cpu.D[1]) & 65535)))
            path = 0;
        if (f) {
            log_tables(f);
            if (valid_pointer(record))
                log_definition(f, record);
            fprintf(f, "O,%llu,%02X,%04X,%06X,%d,%u,%u,%u,%u,%d,%u,%d,%d,%u,%u,%u,%d,%u,%d,%d,%d,%u,%u,%d\n",
                    (unsigned long long)log_frame, tg2_ram16(0x187C) & 255, tg2_ram16(0x1878), record,
                    path, pending.type_in, g_cpu.D[7] & 65535, pending.depth2,
                    pending.d3 & 65535, (int16_t)g_cpu.D[1], pending.d1 >> 16,
                    (int16_t)g_cpu.D[2], (int16_t)pending.d2, pending.d2 >> 16,
                    pending.d4 & 65535, tg2_ram16(0x17E0), (int16_t)tg2_ram16(0x17DC),
                    tg2_ram16(0x242A), (int16_t)tg2_ram16(0x1836), (int16_t)tg2_ram16(0x17BC),
                    (int16_t)tg2_ram16(0x1894), g_ram[0x22E8], tg2_ram16(0x22D8),
                    (int16_t)tg2_ram16(0x2452));
        }
    } else if (pc == 0xB5FA) {
        FILE *f = evidence();
        unsigned header = g_cpu.A[0] & 0xFFFFFF;
        if (f)
            fprintf(f, "H,%llu,%d,%d,%04X,%u,%u,%06X,%d,%d\n", (unsigned long long)log_frame,
                    (int16_t)g_cpu.D[6], (int16_t)tg2_mem16(header), tg2_mem16(header + 2),
                    tg2_mem16(header - 4), g_cpu.D[7] & 65535, g_cpu.A[1] & 0xFFFFFF,
                    (int16_t)g_cpu.D[1], (int16_t)g_cpu.D[2]);
#endif
    }
}

/* ---- Immutable model capture ----------------------------------------- */
int tg2_actors_active(void) {
    static int allowed = -1;
    if (allowed < 0) { const char *s = getenv("TG2_ACTORS"); allowed = !s || *s != '0'; }
    return allowed && tg2_highres_scale() > 1;
}
void tg2_actors_latch(uint32_t pc) { evidence_hook(pc); }
void tg2_actors_log_header(void) {
#ifdef GEN_ENABLE_TRACE
    evidence_hook(0xB5FA);
#endif
}
static void compound_reset(void);
void tg2_actors_begin(Tg2ActorSet *set) { memset(set, 0, sizeof *set); pending.path = 0; compound_reset(); }

/* All addresses/attributes are resolved while the mapper owns this record.
 * Presentation subsequently reads only these pieces and the displayed VRAM. */
static int capture_model(Tg2ActorSet *set, unsigned record, unsigned model,
                         unsigned short *first, unsigned short *count) {
    unsigned art = tg2_mem32(record), table = tg2_mem32(record + 4);
    if (!valid_pointer(art) || !valid_pointer(table) || model >= 40) return 0;
    unsigned h = tg2_mem32(table + model * 4), start = set->piece_count;
    *first = start; *count = 0;
    if (!valid_pointer(h)) return 0;
    for (unsigned n = 0; n < 16; ++n, h += 10) {
        unsigned list = art + 8 + tg2_mem16(h), pieces = tg2_mem16(list);
        unsigned p = (tg2_mem32(list + 2) + art) & 0xFFFFFF;
        unsigned attr = tg2_mem16(h + 6) | tg2_mem16(record + 8);
        if (!valid_pointer(p) || pieces > 128 || start + *count + pieces > TG2_MAX_MODEL_PIECES) break;
        int half = (int16_t)tg2_mem16(h + 2), height = (int16_t)tg2_mem16(h + 4);
        for (unsigned i = 0; i < pieces; ++i, p += 8) {
            Tg2ModelPiece *q = &set->pieces[start + (*count)++];
            unsigned sz = tg2_mem16(p + 2) >> 8, pa = tg2_mem16(p + 4);
            int pw = (((sz >> 2) & 3) + 1) * 8, xoff = (int16_t)tg2_mem16(p + 6);
            q->dx = attr & 0x800 ? half - xoff - pw : -half + xoff;
            q->dy = -height + (int16_t)tg2_mem16(p);
            q->size = sz & 15; q->pad = 0;
            q->attr = (((attr ^ (pa & 0x1800)) + (pa & 2047)) | tg2_ram16(0x234E));
            if (g_ram[0x22E8]) q->attr |= 0x8000;
        }
        if (tg2_mem16(h + 8) == 0x8888) { set->piece_count = start + *count; return *count != 0; }
    }
    *count = 0; return 0;
}
static int tabulated(unsigned kind) {
    return kind == 0x80 || kind == 0xF0 || kind == 0x94 || kind == 0x85 ||
           kind == 0x99 || kind == 0x9A || kind == 0x86 || kind == 0x96 ||
           kind == 0x81 || kind == 0x93 || kind == 0x97 || kind == 0xA1 ||
           kind == 0xA2 || kind == 0xA3 || kind == 0xA4 || kind == 0x87 ||
           kind == 0x82 || kind == 0x90 || kind == 0x95 || kind == 0xA5 ||
           (kind >= 0x8B && kind <= 0x8D) || (kind >= 0x9B && kind <= 0x9F);
}
static unsigned car_model(unsigned guest, unsigned *level) {
    for (unsigned row = 0; row < 24; ++row) {
        int best = -1, runs = 0; unsigned previous = 256;
        for (int col = 0; col < 9; ++col) {
            unsigned m = g_rom[0x57C8 + row * 9 + col];
            if (m != previous) ++runs;
            previous = m;
            if (m == guest && (best < 0 || abs(col - 4) < abs(best - 4))) best = col;
        }
        if (best >= 0) { *level = row; return row == 0 ? guest : g_rom[0x57C8 + (runs == 1 ? 4 : best)]; }
    }
    return guest;
}
/* Model 0's authored reference is the geometric centre of its own ROM
 * depth interval. All audited scenery kinds share that interval [0,2),
 * cars use [0,1). Resolve by kind's table, never by the CURRENT art band.
 * Reference scales on the three captured tracks: scenery 2270.0837, cars
 * 2499.1775. This reference never follows the selected hand-drawn band. */
static double projection_reference(int car) {
    unsigned table = tg2_mem32(car ? 0xFF2226 : 0xFF2222), scales = tg2_mem32(0xFF221E);
    int first = -1, last = -1;
    if (!valid_pointer(table) || !valid_pointer(scales)) return 0;
    for (int d = 0; d < 127; ++d) {
        if (tg2_mem16(table + 2*d) == 0) {
            if (first < 0) first = d;
            last = d;
        } else if (first >= 0) break;
    }
    return first < 0 ? 0 : sqrt((double)tg2_mem16(scales + first*2) * tg2_mem16(scales + (last+1)*2));
}
/* A tunnel's lamps are authored wider than their distance asks for, by up to
 * 40% halfway down: the widths of the eleven native sizes over the first one's,
 * each at the middle of its depth interval, joined by a smooth curve. */
static double lamp_size(double projected) {
    static const double at[] = {1, 0.744, 0.570, 0.399, 0.280, 0.204, 0.146, 0.103, 0.072, 0.051, 0.040};
    static const double wide[] = {1, 0.786, 0.661, 0.554, 0.393, 0.286, 0.196, 0.125, 0.071, 0.054, 0.042};
    if (projected >= 1 || projected <= at[10]) return projected;
    int i = 0;
    while (projected < at[i + 1]) ++i;
    double t = log(projected / at[i]) / log(at[i + 1] / at[i]);
    return wide[i] * pow(wide[i + 1] / wide[i], t);
}
/* Compound poles (task 38). The mapper is entered once with marker $FFFE
 * and the pole's own record; $B65E dispatches kinds $84/$83/$BD to
 * $B986/$B990/$B99A, which read the head record (A4) and the shaft record
 * (D6) from these RAM slots and call $B584 again for every shaft segment
 * (32 px each, `word[$10AA4 + 2*level]`) and for the head, marker $FFFF. */
static int pole_kind(unsigned kind) { return kind == 0x83 || kind == 0x84 || kind == 0xBD; }
static void pole_records(unsigned kind, unsigned *head, unsigned *shaft) {
    unsigned h = kind == 0x84 ? 0x2D46 : kind == 0x83 ? 0x2D42 : 0x2E2A;
    unsigned s = kind == 0x84 ? 0x2F42 : kind == 0x83 ? 0x2F3E : 0x2F3A;
    *head = tg2_ram32(h) & 0xFFFFFF;
    *shaft = tg2_ram32(s) & 0xFFFFFF;
}
static int poles_enabled(void) {
    static int on = -1;
    if (on < 0) { const char *s = getenv("TG2_ACTOR_POLES"); on = !s || *s != '0'; }
    return on;
}
static int compound = -1;
static unsigned compound_head, compound_shaft;
static void compound_reset(void) { compound = -1; }
static int model_has(const Tg2ActorSet *set, unsigned first, unsigned count, int ax, int ay,
                     int x, int y, unsigned attr, unsigned size) {
    for (unsigned k = 0; k < count; ++k) {
        const Tg2ModelPiece *q = &set->pieces[first + k];
        if (attr == q->attr && size == q->size && x == ax + q->dx && y == ay + q->dy) return 1;
    }
    return 0;
}
/* A piece of a model, wherever it is. */
static int model_piece(const Tg2ActorSet *set, unsigned first, unsigned count, unsigned attr, unsigned size) {
    for (unsigned k = 0; k < count; ++k)
        if (attr == set->pieces[first + k].attr && size == set->pieces[first + k].size) return 1;
    return 0;
}
int tg2_actors_piece_expected(const Tg2ActorSet *set, const Tg2Actor *a,
                              int x, int y, unsigned attr, unsigned size) {
    if (!a->compound)
        return model_has(set, a->guest_first, a->guest_count, a->gx, a->gy, x, y, attr, size);
    if (a->mixed)
        /* A synthesized picture interpolates every native piece on its own,
         * pairing it with the nearest like piece of the next picture: when
         * the shaft loses a segment, the spare one may pair with another
         * pole's and land off the column. The piece was emitted for this
         * pole, which is painted whole: only its art must be the pole's. */
        return model_piece(set, a->shaft_guest_first, a->shaft_guest_count, attr, size) ||
               model_piece(set, a->guest_first, a->guest_count, attr, size);
    int segment = (int16_t)tg2_mem16(0x10AA4 + 2u * a->level);
    int d = a->gy, top = a->gy - ((a->scale >> 4) + 2) - 1;
    if (!segment)
        return model_has(set, a->guest_first, a->guest_count, a->gx, a->gy, x, y, attr, size);
    while (d > top) {
        if (d - segment > top) {
            if (model_has(set, a->shaft_guest_first, a->shaft_guest_count, a->gx, d, x, y, attr, size))
                return 1;
            d -= segment;
        } else
            return model_has(set, a->guest_first, a->guest_count, a->gx, top + segment, x, y, attr, size);
    }
    return 0;
}
/* Pieces the guest drew that stay native, by kind, since start. */
static unsigned left_native[256];
unsigned tg2_actors_left_native(unsigned kind) { return left_native[kind & 255]; }
int tg2_actors_object(Tg2ActorSet *set, unsigned piece_index) {
    evidence_hook(0xB584);
    unsigned record = g_cpu.A[1] & 0xFFFFFF, kind = tg2_ram16(0x187C) & 255;
    unsigned marker = tg2_ram16(0x1878);
    int path = pending.path;
    pending.path = 0;
    if (!set) return -1;
    /* A segment or the head of the pole being built belongs to it. */
    if (compound >= 0 && marker == 0xFFFF && pole_kind(kind) && (unsigned)compound < set->count &&
        (record == compound_head || record == compound_shaft))
        return compound;
    compound = -1;
    int pole = pole_kind(kind) && marker == 0xFFFE && poles_enabled();
    int player = record >= 0xFF8E94 && marker == tg2_ram16(0x17D6);
    int projected = path && pending.record == record && !((pending.d1 ^ g_cpu.D[1]) & 65535);
    if ((!player && !projected) ||
        tg2_ram16(0x189E) || (marker == 0xFFFE && !pole) || marker == 0xFD66 ||
        (pole_kind(kind) && !pole) ||
        kind == 0x8A || kind == 0xF8 || kind == 0xF9 || kind == 0xFC || kind == 0xFD ||
        !valid_pointer(record)) { ++set->native_objects; ++left_native[kind]; return -1; }
    if (set->count == TG2_MAX_ACTORS) { ++set->dropped; return -1; }
    Tg2Actor a = {0};
    a.record = record; a.kind = kind; a.path = path;
    a.car = record >= 0xFF8E94; a.guest_model = g_cpu.D[7] & 255;
    unsigned level = a.guest_model;
    a.player = (unsigned char)player;
    a.model = player && !projected ? a.guest_model : a.car ? car_model(a.guest_model, &level) : tabulated(kind) || pole ? 0 : a.guest_model;
    a.fallback = !a.car && !tabulated(kind) && !pole ? 1 : 0;
    a.compound = (unsigned char)pole;
    a.level = level; a.scale = tg2_ram16(0x17E0);
    a.scale4 = pending.d4 & 65535;
    /* $A41C indexes kind $81's moving-object slot with the original low
     * byte at $FF1800. Its projected lateral changes, its slot does not. */
    a.object = kind == 0x81 ? tg2_ram16(0x1800) & 255 : tg2_ram16(0x1878);
    a.lateral = pending.lateral;
    /* $B3A2 halves D2 before signed multiplication, then $B422 doubles
     * that product. Preserve the full original unsigned fraction; the far
     * path has the same input but discards it. D0 at both endpoints = 2*row.
     * Read the same table the ROM uses at $B40C/$B4C4, without integer
     * truncation or dependence on the selected art band. */
    unsigned scales = tg2_mem32(0xFF221E), row = pending.depth2 / 2;
    a.depth = row + pending.fraction / 65536.0;
    /* $A094..$A0AA forms scenery's shared fractional depth from camera
     * position, multiplied by 16; subsequent rows are 4 units apart ($A312).
     * $B058 copies the active camera ($FF193E for 1P) into $FF17F4.
     * Adding that coordinate gives a stable world identity,
     * even when equal kinds/laterals overlap at different depths. */
    a.identity = a.car ? a.object :
        (tg2_mem32(0xFF17F4) << 4) + (row << 16) + pending.fraction;
    a.projection = valid_pointer(scales) && row < 127 ?
        tg2_mem16(scales + 2*row) + (tg2_mem16(scales + 2*row + 2) - (double)tg2_mem16(scales + 2*row)) *
        pending.fraction / 65536.0 : a.scale;
    /* The pole handler's height uses $FF17E0, the scale of the depth row
     * (a step per row, above the interpolated curve). Half a row nearer on
     * the same interpolated table runs through the middle of those steps. */
    if (pole) {
        double near = fmax(0, a.depth - 0.5);
        unsigned r = (unsigned)near;
        a.height_scale = valid_pointer(scales) && r < 127 ?
            tg2_mem16(scales + 2*r) + (tg2_mem16(scales + 2*r + 2) - (double)tg2_mem16(scales + 2*r)) *
            (near - r) : a.scale;
    }
    a.gx = (int16_t)g_cpu.D[1] + 128;
    a.gy = (int16_t)g_cpu.D[2] + (int16_t)tg2_ram16(0x2452) - 128;
    a.x = a.gx + (pending.d1 >> 16) / 65536.0;
    double y = (int16_t)pending.d2 + (path == 1 ? (pending.d2 >> 16) / 65536.0 : 0);
    int limit = (int16_t)tg2_ram16(0x17BC) - 2;
    if (y >= limit) y = limit;
    unsigned shift = tg2_ram16(0x242A);
    y -= ldexp((int16_t)tg2_ram16(0x17DC) * a.scale / 65536.0, -(int)(shift & 63));
    if (kind == 0x82) y -= 1.5 * a.scale / 32;             /* $B508: hung over the road */
    y += (int16_t)tg2_ram16(0x2452) - 128;
    a.y = fmax(a.gy, fmin(a.gy + 255.0/256, y));
    a.clip = (int16_t)tg2_ram16(0x1836) + (int16_t)tg2_ram16(0x2452) - 128;
    a.first_piece = piece_index;
    double reference = projection_reference(a.car);
    a.continuous = reference > 0 ? a.projection / reference : 0;
    if (kind == 0x82) a.continuous = lamp_size(a.continuous);
    if (player) {
        /* While the opening camera closes in, the player's car is a distant
         * car like any rival. It then rests at depth 0 at its native size,
         * where the projection is already above 1. */
        if (!projected || a.depth <= 0) { a.x = a.gx; a.y = a.gy; a.clip = 32767; }
        a.continuous = projected ? fmin(1, a.continuous) : 1;
    }
    unsigned start = set->piece_count;
    if (pole) {
        /* The pole record itself has no mapping; its parts do. */
        unsigned head, shaft;
        pole_records(kind, &head, &shaft);
        if (!capture_model(set, head, a.guest_model, &a.guest_first, &a.guest_count) ||
            !capture_model(set, head, 0, &a.model_first, &a.model_count) ||
            !capture_model(set, shaft, 0, &a.shaft_first, &a.shaft_count) ||
            !capture_model(set, shaft, a.guest_model, &a.shaft_guest_first, &a.shaft_guest_count)) {
            set->piece_count = start; ++set->native_objects; return -1;
        }
        a.high = !!(set->pieces[a.guest_first].attr & 0x8000);
        set->actors[set->count] = a;
        compound = (int)set->count;
        compound_head = head; compound_shaft = shaft;
        return set->count++;
    }
    if (!capture_model(set, record, a.guest_model, &a.guest_first, &a.guest_count)) {
        ++set->dropped; return -1;
    }
    if (!capture_model(set, record, a.model, &a.model_first, &a.model_count)) {
        a.model = a.guest_model; a.model_first = a.guest_first;
        a.model_count = a.guest_count; a.fallback = 2;
    }
    if (set->piece_count < start) return -1;
    a.high = !!(set->pieces[a.guest_first].attr & 0x8000);
    set->actors[set->count] = a;
    return set->count++;
}

/* ---- Per-picture indexed art, deduplicated by the captured pieces ------ */
typedef struct {
    unsigned first, count;
    int x0, y0, w, h;
    unsigned char *texels;
} Art;
typedef struct {
    Tg2Actor actor;
    int art, promoted;
    const Tg2CarArt *vector; /* the car's or object's vector drawing, or NULL */
    int mirror;
    const Tg2CarArt *head_vector;               /* compound pole: its head's */
    int head_mirror;
    int head;            /* compound pole: head art layered over `art` (-1) */
    double head_dy;      /* its base, model-0 texels above the anchor       */
    float size, stepped_size;
    int continuous_size;
    unsigned native_blocked, pole_blocked, pole_overpaint;
    unsigned pixels, pieces, inside, matched, position_mismatches, palettes, priorities, guest_palettes, guest_priorities;
    double drawn_x, drawn_y;
    int draw_origin, draw_scale;
    int box[4], guest_box[4];
} Prepared;
static Art art_cache[TG2_MAX_ACTORS * 2 + 1];      /* + the plane-A car */
static Prepared prepared[TG2_MAX_ACTORS + 1];
static unsigned art_count, prepared_count;
static unsigned char native_kind[2048];
void tg2_actors_note_native(unsigned piece, unsigned kind) {
    if(piece<2048) native_kind[piece]=kind;
}
static const Tg2ActorSet *prepared_set;
static int raster_model(const GVDP *v, unsigned first, unsigned count) {
    const Tg2ModelPiece *pieces = prepared_set->pieces + first;
    for (unsigned i = 0; i < art_count; ++i) {
        Art *a = &art_cache[i];
        if (count == a->count && !memcmp(pieces, prepared_set->pieces + a->first, count * sizeof *pieces)) return i;
    }
    if (!count || art_count == TG2_MAX_ACTORS * 2) return -1;
    int x0 = 32767, y0 = 32767, x1 = -32768, y1 = -32768;
    for (unsigned i = 0; i < count; ++i) {
        const Tg2ModelPiece *p = &pieces[i];
        int w = (((p->size >> 2) & 3) + 1)*8, h = ((p->size & 3) + 1)*8;
        if (p->dx < x0) x0 = p->dx;
        if (p->dy < y0) y0 = p->dy;
        if (p->dx+w > x1) x1 = p->dx+w;
        if (p->dy+h > y1) y1 = p->dy+h;
    }
    int w = x1-x0, h = y1-y0;
    if (w <= 0 || h <= 0 || w > 256 || h > 256) return -1;
    unsigned char *texels = calloc((size_t)w, h);
    if (!texels) return -1;
    int lx = w, ly = h, rx = 0, ry = 0;
    for (unsigned i = 0; i < count; ++i) {
        const Tg2ModelPiece *p = &pieces[i];
        int pw = (((p->size >> 2) & 3) + 1)*8, ph = ((p->size & 3) + 1)*8;
        for (int dy = 0; dy < ph; ++dy) for (int dx = 0; dx < pw; ++dx) {
            int sx = p->attr & 0x800 ? pw-1-dx : dx, sy = p->attr & 0x1000 ? ph-1-dy : dy;
            unsigned tile = ((p->attr & 2047) + (sx/8)*(ph/8) + sy/8) & 2047;
            unsigned b = v->vram[(tile*32+(sy&7)*4+(sx&7)/2)&65535];
            unsigned c = sx&1 ? b&15 : b>>4;
            if (!c) continue;
            int x = p->dx-x0+dx, y = p->dy-y0+dy;
            texels[y*w+x] = c | ((p->attr >> 9)&48) | ((p->attr >> 8)&128);
            if (x < lx) lx=x; if (y < ly) ly=y;
            if (x+1 > rx) rx=x+1; if (y+1 > ry) ry=y+1;
        }
    }
    if (rx <= lx || ry <= ly) { free(texels); return -1; }
    /* Crop to opaque extent; transparent texels still have zero coverage. */
    int cw=rx-lx, ch=ry-ly;
    for (int y=0;y<ch;++y) memmove(texels+y*cw,texels+(y+ly)*w+lx,cw);
    Art *a = &art_cache[art_count];
    *a = (Art){first,count,x0+lx,y0+ly,cw,ch,texels};
    return art_count++;
}
/* A pole drawn from its parts' most detailed models (task 38), in model-0
 * texels (level 0 = native pixels of the nearest band). It follows the
 * stacking of $B9A2..$B9F2: shaft segments of word[$10AA4] (32) rows from
 * the ground up while another fits under the top, then the head with its
 * base one segment above the top. The top is the game's own height,
 * scale/16 + 3 native pixels, with the depth table interpolated half a row
 * nearer (Tg2Actor.height_scale: the middle of the guest's per-row steps),
 * divided by the drawn size so the pole keeps its native height on average.
 * The top is not rounded: the head is painted as its own layer at a
 * fractional offset (*head_dy), so the pole grows smoothly. Returns the
 * shaft composite, whose segments sit on whole segment multiples. */
static int pole_art(int shaft, double scale, double size, double *head_dy) {
    if (size <= 0 || scale <= 0 || art_count == TG2_MAX_ACTORS * 2) return -1;
    const Art *s = &art_cache[shaft];
    int segment = (int)tg2_mem16(0x10AA4);
    double top = -(scale / 16.0 + 3.0) / size;
    if (segment <= 0 || top > -1) return -1;
    int count = 0;
    while (-count * segment - segment > top && count < 64) ++count;
    *head_dy = top + segment;
    if (!count) return -2;                       /* the head alone */
    int y0 = -(count - 1) * segment + s->y0, y1 = s->y0 + s->h, w = s->w, hgt = y1 - y0;
    if (w <= 0 || hgt <= 0 || hgt > 2048) return -1;
    unsigned char *texels = calloc((size_t)w, (size_t)hgt);
    if (!texels) return -1;
    for (int i = 0; i < count; ++i) {
        int base = -i * segment;
        for (int y = 0; y < s->h; ++y) for (int x = 0; x < w; ++x) {
            unsigned char t = s->texels[y * w + x];
            if (t) texels[(base + s->y0 + y - y0) * w + x] = t;
        }
    }
    /* count = ~0: never mistaken for a captured model by raster_model(). */
    art_cache[art_count] = (Art){0, ~0u, s->x0, y0, w, hgt, texels};
    return (int)art_count++;
}
/* Owner-approved continuous sizing is the N x default. The old authored
 * ladder remains available only through TG2_ACTOR_SIZE=stepped. */
static float actor_size_policy(float stepped, double projected, int *selected) {
    static int continuous=-1;
    if (continuous<0) {
        const char *s=getenv("TG2_ACTOR_SIZE");
        continuous=!s || strcmp(s,"stepped");
    }
    *selected = continuous && projected > 0;
    return *selected ? projected : stepped;
}
/* The player's car on plane A, always at the same cells of the map: 8x4 while
 * driving, 12x5 in the crash spin and 12x10 in the rollover, on one of two
 * rows (neither happens with weather or near a tunnel, where the car is a
 * sprite). The larger boxes come first: they cover the smaller ones. Where it stands comes from the scroll of
 * the rows that show it. */
enum { CAR_MAX_W = 96, CAR_MAX_H = 80, PLANE_BOXES = 4, DRIVE_BOX = 3 };
static const struct { int x, y, w, h; } k_plane_box[PLANE_BOXES] =
    {{336, 8, 96, 80}, {336, 0, 96, 80}, {336, 48, 96, 40}, {352, 56, 64, 32}};
static struct {
    int on, unknown, seen, x, y, index, map_x, map_y, w, h;
    unsigned char texels[CAR_MAX_H][CAR_MAX_W];
} plane_car;
/* Totals for qualification: frames of the crash (all, rollover), dust drawn,
 * dust left native, frames whose player car is no known drawing, jumps. */
static unsigned crash_frames[2], dust_drawn, dust_native, unknown_frames, jump_frames;
static int plane_scroll(const GVDP *v, int line) {
    int mode = v->reg[11] & 3, y = mode == 0 ? 0 : mode == 2 ? line & ~7 : line;
    return (int)(tg2_word(v->vram, ((v->reg[13] & 63u) << 10) + (unsigned)y * 4) & 511);
}
/* Read the box as a car. 0: it is not all high-priority cells, or empty. */
static int read_plane_car(const GVDP *v, int box) {
    unsigned names = (v->reg[2] & 56u) << 10;
    int cw = k_plane_box[box].w, ch = k_plane_box[box].h, lx = cw, ly = ch, rx = 0, ry = 0;
    plane_car.map_x = k_plane_box[box].x; plane_car.map_y = k_plane_box[box].y;
    plane_car.w = cw; plane_car.h = ch;
    for (int y = 0; y < ch; ++y) {
        for (int x = 0; x < cw; ++x) {
            unsigned a = tg2_word(v->vram, names + (unsigned)((plane_car.map_y + y) / 8 * 64 + (plane_car.map_x + x) / 8) * 2);
            if (!(a & 0x8000)) return 0;
            unsigned px = (unsigned)x & 7, py = (unsigned)y & 7;
            if (a & 0x800) px ^= 7;
            if (a & 0x1000) py ^= 7;
            unsigned b = v->vram[((a & 2047) * 32 + py * 4 + px / 2) & 65535], c = px & 1 ? b & 15 : b >> 4;
            plane_car.texels[y][x] = (unsigned char)(c ? c | ((a >> 9) & 48) | 128 : 0);
            if (!c) continue;
            if (x < lx) lx = x;
            if (y < ly) ly = y;
            if (x + 1 > rx) rx = x + 1;
            if (y + 1 > ry) ry = y + 1;
        }
    }
    if (rx <= lx || ry <= ly) return 0;
    int w = rx - lx, h = ry - ly, mirror;
    unsigned char *texels = malloc((size_t)w * (size_t)h);
    if (!texels) return 0;
    for (int y = 0; y < h; ++y) memcpy(texels + y * w, &plane_car.texels[ly + y][lx], (size_t)w);
    const Tg2CarArt *vector = tg2_car_vector(texels, w, h, &mirror);
    if (!vector) { free(texels); plane_car.unknown = 1; return 1; }
    plane_car.on = 1;
    crash_frames[0] += box != DRIVE_BOX; crash_frames[1] += box < 2;
    plane_car.index = (int)prepared_count;
    Prepared *p = &prepared[prepared_count++];
    memset(p, 0, sizeof *p);
    p->actor.car = p->actor.player = p->actor.high = 1;
    p->actor.clip = 32767;
    p->vector = vector; p->mirror = mirror; p->head = -1;
    p->size = p->stepped_size = 1;              /* promoted by its first row */
    p->art = (int)art_count;
    art_cache[art_count++] = (Art){0, ~0u, lx - cw / 2, ly - ch, w, h, texels};
    return 1;
}
static void prepare_plane_car(const GVDP *v) {
    plane_car.on = plane_car.unknown = plane_car.seen = 0;
    if (tg2_highres_scale() < 2 || art_count > TG2_MAX_ACTORS * 2 || !(v->reg[1] & 64)) return;
    for (int box = 0; box < PLANE_BOXES && !read_plane_car(v, box); ++box) {}
}
void tg2_actors_strip_plane_car(const GVDP *v, int line, int nw, GVDPRasterRow *row,
                                const unsigned char *hi, unsigned short *owners, unsigned char *changed) {
    if (!plane_car.on && !plane_car.unknown) return;
    int y = ((line + (int)(v->vsram[0] & 511)) & 511) - plane_car.map_y, offset = ((int)row->width - nw) / 2;
    if (y < 0 || y >= plane_car.h) return;
    int left = ((plane_car.map_x + plane_scroll(v, line) + 128) & 511) - 128;
    if (left <= -plane_car.w || left >= nw) return;
    if (!plane_car.seen) {
        unknown_frames += !!plane_car.unknown;
        plane_car.seen = 1; plane_car.x = left; plane_car.y = line - y;
        if (plane_car.on) {
            Prepared *p = &prepared[plane_car.index];
            p->actor.x = left + plane_car.w / 2; p->actor.y = plane_car.y + plane_car.h;
            p->promoted = 1;
        }
    } else if (left != plane_car.x || line - y != plane_car.y) return;
    for (int x = 0; x < plane_car.w && plane_car.on; ++x) {
        int at = plane_car.x + x;
        if (at < 0 || at >= nw || !plane_car.texels[y][x]) continue;
        row->plane_a[at + offset] = 0;
        changed[at] = 1;
        if (!hi[at]) owners[at] = 0;
    }
}
/* The two nitro flames of the frame, or the dust a wheel throws up, or the two
 * halves of the shadow of the thrown car (drawn whole with the first, the other
 * has no art): SAT entry, place and drawing. */
enum { FLAME_W = 24, FLAME_H = 8 };
enum { FLAME = 0, DUST = 1, SHADOW_BELOW = 2, MAX_FLAMES = 4 };
static struct { int link, x, y, mirror, taken, kind; unsigned base; const Tg2CarArt *art; } flames[MAX_FLAMES];
static unsigned flame_count;
int tg2_actors_tread_sprite(unsigned attr, unsigned size, int line) {
    return size == 8 && line >= 190 && (attr == 0x818F || attr == 0x898F || attr == 0x8192 || attr == 0x8992);
}
/* The dust uses the first of the same tiles as one 16x16 sprite. */
static void prepare_dust(const GVDP *v, int link, unsigned attr, int x, int y) {
    unsigned char texels[TG2_DUST_SIZE * TG2_DUST_SIZE];
    for (int r = 0; r < TG2_DUST_SIZE; ++r) for (int c = 0; c < TG2_DUST_SIZE; ++c) {
        unsigned b = v->vram[((attr & 2047) * 32 + (unsigned)(c / 8 * 64 + r * 4 + (c & 7) / 2)) & 65535];
        texels[r * TG2_DUST_SIZE + c] = (unsigned char)(c & 1 ? b & 15 : b >> 4);
    }
    const Tg2CarArt *art = tg2_dust_vector(texels);
    if (!art) { ++dust_native; return; }
    flames[flame_count].link = link; flames[flame_count].art = art;
    flames[flame_count].x = x; flames[flame_count].y = y;
    flames[flame_count].mirror = !!(attr & 0x800); flames[flame_count].taken = 0;
    flames[flame_count].kind = DUST;
    flames[flame_count++].base = (attr >> 9) & 48;
}
/* The shadow of the car in the air: two low-priority sprites side by side,
 * 32x8 from tile $18F in the rollover, 24x16 from tile $126 in a jump. */
static void prepare_air_shadow(const GVDP *v, int link, unsigned attr, unsigned first, int cols, int rows, int x, int y) {
    enum { MOST = 64 * 16 };
    unsigned char texels[MOST];
    int mirror = !!(attr & 0x800), w = cols * 16, h = rows * 8;     /* both sprites */
    const Tg2CarArt *art = NULL;
    if ((attr & 2047) == first) {
        for (int r = 0; r < h; ++r) for (int c = 0; c < w; ++c) {
            unsigned b = v->vram[((first + (unsigned)(c / 8 * rows + r / 8)) * 32 + (unsigned)((r & 7) * 4 + (c & 7) / 2)) & 65535];
            texels[r * w + c] = (unsigned char)(c & 1 ? b & 15 : b >> 4);
        }
        art = tg2_air_shadow_vector(texels, w, h);
        if (!art) { ++dust_native; return; }
        x -= mirror * w / 2;
    }
    flames[flame_count].link = link; flames[flame_count].art = art;
    flames[flame_count].x = x; flames[flame_count].y = y;
    flames[flame_count].mirror = mirror; flames[flame_count].taken = 0;
    flames[flame_count].kind = SHADOW_BELOW;
    flames[flame_count++].base = (attr >> 9) & 48;
}
/* The car in a jump: a 32x8 and a 32x32 sprite (tiles $112 and $116) and the
 * same two mirrored to their right. */
enum { JUMP_W = 64, JUMP_H = 40 };
static struct { int links[4], on; } jump_car;
static void prepare_jump_car(const GVDP *v) {
    unsigned sat = (v->reg[5] & 127u) << 9;
    int link = 0, found = 0, x[4], y[4];
    unsigned attrs[4];
    jump_car.on = 0;
    if (tg2_highres_scale() < 2 || art_count > TG2_MAX_ACTORS * 2 || !(v->reg[1] & 64)) return;
    for (int n = 0; n < 64; ++n) {
        unsigned e = sat + (unsigned)link * 8, attr = tg2_word(v->vram, e + 4), size = v->vram[(e + 2) & 65535];
        int part = size == 12 && (attr & 0x17FF) == 0x112 ? 0 : size == 15 && (attr & 0x17FF) == 0x116 ? 1 : -1;
        if (part >= 0) {
            part += attr & 0x800 ? 2 : 0;
            if (found & 1 << part) return;
            found |= 1 << part;
            jump_car.links[part] = link; attrs[part] = attr;
            x[part] = (int)(tg2_word(v->vram, e + 6) & 1023) - 128;
            y[part] = (int)(tg2_word(v->vram, e) & 1023) - 128;
        }
        link = v->vram[(e + 3) & 65535] & 127;
        if (!link) break;
    }
    if (found != 15) return;
    for (int i = 1; i < 4; ++i)
        if (x[i] != x[0] + (i & 2) * 16 || y[i] != y[0] + (i & 1) * 8 || (attrs[i] ^ attrs[0]) & 0xE000) return;
    unsigned char all[JUMP_H][JUMP_W], flags = (unsigned char)(((attrs[0] >> 9) & 48) | ((attrs[0] >> 8) & 128));
    int lx = JUMP_W, ly = JUMP_H, ry = 0, mirror;
    for (int r = 0; r < JUMP_H; ++r) for (int c = 0; c < JUMP_W / 2; ++c) {
        unsigned tile = r < 8 ? 0x112u + (unsigned)c / 8 : 0x116u + (unsigned)(c / 8 * 4 + (r - 8) / 8);
        unsigned b = v->vram[(tile * 32 + (unsigned)((r & 7) * 4 + (c & 7) / 2)) & 65535];
        b = c & 1 ? b & 15 : b >> 4;
        all[r][c] = all[r][JUMP_W - 1 - c] = (unsigned char)(b ? b | flags : 0);
        if (!b) continue;
        if (c < lx) lx = c;
        if (r < ly) ly = r;
        if (r + 1 > ry) ry = r + 1;
    }
    int w = JUMP_W - 2 * lx, h = ry - ly;
    if (w <= 0 || h <= 0) return;
    unsigned char *texels = malloc((size_t)w * (size_t)h);
    if (!texels) return;
    for (int r = 0; r < h; ++r) memcpy(texels + r * w, &all[ly + r][lx], (size_t)w);
    const Tg2CarArt *vector = tg2_car_vector(texels, w, h, &mirror);
    if (!vector) { free(texels); ++unknown_frames; return; }
    jump_car.on = 1; ++jump_frames;
    Prepared *p = &prepared[prepared_count++];
    memset(p, 0, sizeof *p);
    p->actor.car = p->actor.player = p->promoted = 1;
    p->actor.high = flags >> 7;
    p->actor.x = x[0] + JUMP_W / 2; p->actor.y = y[0] + JUMP_H;
    p->actor.clip = 32767;
    p->actor.first_piece = TG2_FRONT_TREAD - 1; /* nearer than any scenery */
    p->vector = vector; p->mirror = 0; p->head = -1;
    p->size = p->stepped_size = 1;
    p->art = (int)art_count;
    art_cache[art_count++] = (Art){0, ~0u, lx - JUMP_W / 2, ly - JUMP_H, w, h, texels};
}
static void prepare_flames(const GVDP *v) {
    unsigned sat = (v->reg[5] & 127u) << 9;
    int link = 0;
    for (int n = 0; n < 64 && flame_count < MAX_FLAMES; ++n) {
        unsigned e = sat + (unsigned)link * 8, attr = tg2_word(v->vram, e + 4);
        int y = (int)(tg2_word(v->vram, e) & 1023) - 128, x = (int)(tg2_word(v->vram, e + 6) & 1023) - 128;
        if (v->vram[(e + 2) & 65535] == 5 && (attr == 0x818F || attr == 0x898F)) prepare_dust(v, link, attr, x, y);
        else if (v->vram[(e + 2) & 65535] == 12 && ((attr & ~0x800u) == 0x18F || (attr & ~0x800u) == 0x193))
            prepare_air_shadow(v, link, attr, 0x18F, 4, 1, x, y);
        else if (jump_car.on && v->vram[(e + 2) & 65535] == 9 && ((attr & 0x1FFF) == 0x126 || (attr & 0x1FFF) == 0x12C))
            prepare_air_shadow(v, link, attr, 0x126, 3, 2, x, y);
        else if (tg2_actors_tread_sprite(attr, v->vram[(e + 2) & 65535], y)) {
            unsigned char all[FLAME_H][FLAME_W], cut[FLAME_H * FLAME_W];
            int x0 = FLAME_W, y0 = FLAME_H, x1 = 0, y1 = 0;
            for (int r = 0; r < FLAME_H; ++r) for (int c = 0; c < FLAME_W; ++c) {
                int sx = attr & 0x800 ? FLAME_W - 1 - c : c;
                unsigned b = v->vram[((attr & 2047) * 32 + (unsigned)(sx / 8 * 32 + r * 4 + (sx & 7) / 2)) & 65535];
                b = sx & 1 ? b & 15 : b >> 4;
                all[r][c] = b == 11 || b == 12 ? (unsigned char)b : 0;
                if (!all[r][c]) continue;
                if (c < x0) x0 = c;
                if (r < y0) y0 = r;
                if (c + 1 > x1) x1 = c + 1;
                if (r + 1 > y1) y1 = r + 1;
            }
            int w = x1 - x0, h = y1 - y0, mirror;
            for (int r = 0; r < h; ++r) memcpy(cut + r * w, &all[y0 + r][x0], (size_t)w);
            const Tg2CarArt *art = w > 0 ? tg2_flame_vector(cut, w, h, &mirror) : NULL;
            if (art) {
                flames[flame_count].link = link; flames[flame_count].art = art;
                flames[flame_count].x = x + x0; flames[flame_count].y = y + y0;
                flames[flame_count].mirror = mirror; flames[flame_count].taken = 0;
                flames[flame_count].kind = FLAME;
                flames[flame_count++].base = (attr >> 9) & 48;
            }
        }
        link = v->vram[(e + 3) & 65535] & 127;
        if (!link) break;
    }
    if (flame_count == 1 && !flames[0].art) flame_count = 0;    /* half a shadow */
}
/* The message in the middle of the picture: up to three sprites from tile
 * $1A9 on. The number before LAPS LEFT is a sprite, and a drawing, of its own.
 * PAUSE is two sprites from tile $19F on. */
enum { PAUSE_TILE = 0x19F, MESSAGE_TILE = 0x1A9, MESSAGE_END = 0x1BB, MESSAGE_W = 96, MESSAGE_H = 24 };
enum { TEXT = 0, NUMBER, PAUSE, MESSAGES };
static struct { int links[8], count, x, y; const Tg2CarArt *art; } messages[MESSAGES];
static unsigned message_drawn, message_native, message_unknown;
static void prepare_messages(const GVDP *v) {
    static unsigned char all[MESSAGE_H][MESSAGE_W], cut[MESSAGE_H * MESSAGE_W];
    unsigned sat = (v->reg[5] & 127u) << 9;
    int link = 0, used_by[MESSAGES] = {0}, lefts[MESSAGES], tops[MESSAGES];
    for (int part = 0; part < MESSAGES; ++part) { messages[part].count = 0; lefts[part] = tops[part] = 32767; }
    if (tg2_highres_scale() < 2 || !(v->reg[1] & 64)) return;
    for (int n = 0; n < 64; ++n) {
        unsigned e = sat + (unsigned)link * 8, attr = tg2_word(v->vram, e + 4), tile = attr & 2047;
        if ((attr & 0xF800) == 0x8000 && tile >= PAUSE_TILE && tile < MESSAGE_END) {
            int part = tile < MESSAGE_TILE ? PAUSE : tile == MESSAGE_TILE && v->vram[(e + 2) & 65535] == 1 ? NUMBER : TEXT;
            int y = (int)(tg2_word(v->vram, e) & 1023) - 128, x = (int)(tg2_word(v->vram, e + 6) & 1023) - 128;
            if (used_by[part] < 8) messages[part].links[used_by[part]++] = link;
            if (x < lefts[part]) lefts[part] = x;
            if (y < tops[part]) tops[part] = y;
        }
        link = v->vram[(e + 3) & 65535] & 127;
        if (!link) break;
    }
    for (int part = 0; part < MESSAGES; ++part) {
        int left = lefts[part], top = tops[part], x0 = MESSAGE_W, y0 = MESSAGE_H, x1 = 0, y1 = 0, used = used_by[part], fits = 1;
        if (!used) continue;
        memset(all, 0, sizeof all);
        for (int i = 0; i < used; ++i) {
            unsigned e = sat + (unsigned)messages[part].links[i] * 8, tile = tg2_word(v->vram, e + 4) & 2047u, size = v->vram[(e + 2) & 65535];
            int y = (int)(tg2_word(v->vram, e) & 1023) - 128 - top, x = (int)(tg2_word(v->vram, e + 6) & 1023) - 128 - left;
            int w = (int)((size >> 2 & 3) + 1) * 8, h = (int)((size & 3) + 1) * 8;
            if (x + w > MESSAGE_W || y + h > MESSAGE_H) { fits = 0; break; }
            for (int r = 0; r < h; ++r) for (int c = 0; c < w; ++c) {
                unsigned b = v->vram[((tile + (unsigned)(c / 8 * (h / 8) + r / 8)) * 32 + (unsigned)((r & 7) * 4 + (c & 7) / 2)) & 65535];
                b = c & 1 ? b & 15 : b >> 4;
                if (!b || all[y + r][x + c]) continue;
                all[y + r][x + c] = (unsigned char)b;
                if (x + c < x0) x0 = x + c;
                if (y + r < y0) y0 = y + r;
                if (x + c + 1 > x1) x1 = x + c + 1;
                if (y + r + 1 > y1) y1 = y + r + 1;
            }
        }
        if (x1 <= x0) continue;
        if (!fits) { ++message_native; continue; }
        for (int r = y0; r < y1; ++r) memcpy(cut + (r - y0) * (x1 - x0), &all[r][x0], (size_t)(x1 - x0));
        const Tg2CarArt *art = tg2_message_vector(cut, x1 - x0, y1 - y0, x0);
        if (!art) { ++message_native; message_unknown = tg2_art_hash(cut, x1 - x0, y1 - y0); continue; }
        messages[part].art = art; messages[part].count = used;
        messages[part].x = left + x0; messages[part].y = top + y0;
        ++message_drawn;
    }
}
void tg2_actors_messages(unsigned *drawn, unsigned *native, unsigned *unknown) { *drawn = message_drawn; *native = message_native; *unknown = message_unknown; }
int tg2_actors_flame(int link) {
    for (int part = 0; part < MESSAGES; ++part)
        for (int i = 0; i < messages[part].count; ++i) if (messages[part].links[i] == link) return 2;
    for (int i = 0; i < 4 && jump_car.on; ++i) if (jump_car.links[i] == link) return 2;
    for (unsigned f = 0; f < flame_count; ++f) {
        if (flames[f].link != link) continue;
        for (unsigned i = 0; i < prepared_count && !flames[f].taken; ++i) {
            const Prepared *p = &prepared[i];
            flames[f].taken = p->actor.player && p->vector && p->promoted && p->actor.depth <= 0;
        }
        return flames[f].taken ? 1 + (flames[f].kind != FLAME) : 0;
    }
    return 0;
}
/* A drawing at its native size, its top left at native (x, y). `over` paints it
 * in front of everything, otherwise native sprites stay in front. */
static void paint_flat(const Tg2ActorCanvas *c, const Tg2CarArt *art, int at_x, int at_y, int mirror, unsigned base, int over) {
    int n = c->scale, sw = art->width * TG2_CAR_SAMPLES, taps = n < 6 ? 4 : 2;
    int left = (at_x + c->origin) * n, top = at_y * n;
    double gap = (double)TG2_CAR_SAMPLES / n;
    int at[TG2_HIGHRES_MAX_SCALE * 4];      /* one native pixel's samples; they repeat */
    for (int i = 0; i < n * taps; ++i) at[i] = (int)((i / taps + (i % taps + 0.5) / taps) * gap);
    for (int py = 0; py < art->height * n; ++py) {
        int y = top + py, row = y / n;
        if (y < 0 || row >= c->rows || !c->row_ok[row]) continue;
        uint32_t *line = c->pixels + (size_t)y * c->stride, pal[16];
        for (int t = 0; t < 16; ++t) pal[t] = genesis_dac_cram_to_argb(c->state[row].cram[(base + t) & 63], 0);
        for (int cell = 0; cell < art->width; ++cell) for (int part = 0; part < n; ++part) {
            int px = cell * n + part, x = left + px;
            if (x < 0 || x >= c->width) continue;
            unsigned front = c->front[row][at_x + c->origin + cell], rgb[3] = {0}, hit = 0, all = 2u * (unsigned)(taps * taps);
            if (!over && front && front != TG2_FRONT_TREAD) continue;
            for (int j = 0; j < taps; ++j) for (int i = 0; i < taps; ++i) {
                int sx = cell * TG2_CAR_SAMPLES + at[part * taps + i];
                int sy = py / n * TG2_CAR_SAMPLES + at[py % n * taps + j];
                unsigned t = art->samples[(size_t)sy * sw + (mirror ? sw - 1 - sx : sx)], weight = 2;
                if (!t) continue;
                if (t == TG2_CAR_SHADOW) { t = 5; weight = 1; }
                uint32_t colour = pal[t];
                hit += weight;             /* in half samples */
                for (int ch = 0; ch < 3; ++ch) rgb[ch] += ((colour >> (ch * 8)) & 255) * weight;
            }
            if (!hit) continue;
            uint32_t colour = 0xFF000000u;
            for (int ch = 0; ch < 3; ++ch)
                colour |= ((rgb[ch] + ((line[x] >> (ch * 8)) & 255) * (all - hit) + all / 2) / all) << (ch * 8);
            line[x] = colour;
        }
    }
}
/* The shadow goes below the player's car, the rest above it. */
static void paint_flames(const Tg2ActorCanvas *c, int below) {
    for (unsigned f = 0; f < flame_count; ++f) {
        if ((flames[f].kind == SHADOW_BELOW) != below) continue;
        if (flames[f].kind != FLAME && flames[f].art) ++*(flames[f].taken ? &dust_drawn : &dust_native);
        if (flames[f].taken && flames[f].art)
            paint_flat(c, flames[f].art, flames[f].x, flames[f].y, flames[f].mirror, flames[f].base, 0);
    }
}
void tg2_actors_paint_messages(const Tg2ActorCanvas *c) {
    for (int part = 0; part < MESSAGES; ++part)
        if (messages[part].count) paint_flat(c, messages[part].art, messages[part].x, messages[part].y, 0, 0, 1);
}
void tg2_actors_prepare(const GVDP *v, const Tg2ActorSet *set) {
    plane_car.on=plane_car.unknown=jump_car.on=0; flame_count=0;
    for (int part=0;part<MESSAGES;++part) messages[part].count=0;
    for (unsigned i=0;i<art_count;++i) free(art_cache[i].texels);
    art_count=prepared_count=0; prepared_set=set;
    memset(native_kind,0,sizeof native_kind);
    if (!v || !set || !tg2_actors_active()) return;
    prepared_count=set->count;
    for (unsigned i=0;i<set->count;++i) {
        Prepared *p=&prepared[i]; memset(p,0,sizeof *p); p->actor=set->actors[i];
        Tg2Actor *a=&p->actor;
        int guest=raster_model(v,a->guest_first,a->guest_count), model=raster_model(v,a->model_first,a->model_count);
        if (guest<0) continue;
        p->head=-1;
        if (a->compound) {
            int shaft=raster_model(v,a->shaft_first,a->shaft_count), body=-1;
            if (model>=0 && shaft>=0) body=pole_art(shaft,a->height_scale,a->continuous,&p->head_dy);
            if (body==-1) continue;                /* stays native */
            p->head=model;
            if (body>=0) model=body;               /* else the head alone */
        }
        if (model<0) { model=guest; a->fallback=3; }
        Art *g=&art_cache[guest], *m=&art_cache[model];
        p->guest_box[0]=a->gx+g->x0; p->guest_box[1]=a->gy+g->y0;
        p->guest_box[2]=p->guest_box[0]+g->w; p->guest_box[3]=p->guest_box[1]+g->h;
        p->size=m->w>=m->h ? (float)g->w/m->w : (float)g->h/m->h;
        if (a->compound) p->size=(float)g->w/art_cache[p->head].w; /* the head's ladder */
        if (p->size>1 && !a->compound) { model=guest; p->size=1; a->fallback=4; }
        if (model==guest) a->model=a->guest_model;
        p->stepped_size=p->size;
        p->size=actor_size_policy(p->size,a->fallback?0:a->continuous,&p->continuous_size);
        /* The composite's height was built for the continuous size. */
        if (a->compound) { p->size=(float)a->continuous; p->continuous_size=1; }
        if (a->car) p->vector=tg2_car_vector(art_cache[model].texels,art_cache[model].w,art_cache[model].h,&p->mirror);
        else if (p->head<0) p->vector=tg2_object_vector(art_cache[model].texels,art_cache[model].w,art_cache[model].h,&p->mirror);
        else {
            const Art *top=&art_cache[p->head];
            p->head_vector=tg2_object_vector(top->texels,top->w,top->h,&p->head_mirror);
            if (p->head_vector && model!=p->head) {
                p->vector=tg2_shaft_vector(art_cache[model].texels,art_cache[model].w,art_cache[model].h);
                if (!p->vector) p->head_vector=NULL;
            }
        }
        if (a->player && !p->vector) continue;     /* stays native */
        p->art=model; p->promoted=1;
        for(int n=0;n<g->w*g->h;++n) if(g->texels[n]) {
            p->guest_palettes|=1u<<((g->texels[n]>>4)&3);
            p->guest_priorities|=1u<<(g->texels[n]>>7);
        }
        for (int layer=0;layer<2;++layer) {
            if (layer && p->head<0) break;
            m=&art_cache[layer?p->head:model];
            for (int n=0;n<m->w*m->h;++n) if (m->texels[n]) {
                p->palettes |= 1u<<((m->texels[n]>>4)&3);
                p->priorities |= 1u<<(m->texels[n]>>7);
            }
        }
    }
    prepare_plane_car(v);
    if (!plane_car.on) prepare_jump_car(v);
    prepare_flames(v);
    prepare_messages(v);
}
unsigned tg2_actors_dropped(void) { return prepared_set?prepared_set->dropped:0; }
unsigned tg2_actors_native_objects(void) { return prepared_set?prepared_set->native_objects:0; }
int tg2_actors_promoted(int index) {
    return index>=0 && (unsigned)index<prepared_count && prepared[index].promoted;
}
void tg2_actors_note_sat(int index, unsigned pieces, unsigned inside, unsigned matched, unsigned position_mismatches) {
    if (index<0 || (unsigned)index>=prepared_count) return;
    prepared[index].position_mismatches=position_mismatches;
    prepared[index].pieces=pieces; prepared[index].inside=inside; prepared[index].matched=matched;
    if (!pieces || position_mismatches || inside != matched) {
        /* Respect the guest emitter's final culling/SAT allocation. A piece
         * captured before that decision is insufficient to replace an actor. */
        prepared[index].promoted=0;
        prepared[index].actor.fallback=!pieces?6:position_mismatches?7:5;
    }
}
static unsigned vector_cars, native_cars;
static unsigned vector_objects, native_objects;           /* since start */
/* A vector drawing: exact shapes averaged over each output pixel, four samples
 * across or more (the leaves of a distant tree are finer than a pixel), with
 * the palette line and priority of its sprites. `m` is the native art it
 * replaces, `rise` how many of its pixels above the anchor it stands. */
static void paint_vector(const Tg2ActorCanvas *c, Prepared *p, const Art *m, const Tg2CarArt *art, int mirror, double rise) {
    enum { TAPS = 8 };
    const Tg2Actor *a=&p->actor;
    double k=p->size*c->scale, ax=(a->x+c->origin)*c->scale, ay=a->y*c->scale+rise*k;
    int sw=art->width*TG2_CAR_SAMPLES, sh=(art->height?art->height:m->h)*TG2_CAR_SAMPLES;
    double unit=TG2_CAR_SAMPLES/k;              /* samples per output pixel */
    int taps=(int)ceil(a->car?fmin(unit,4):fmin(unit,fmax(4,fmin(TAPS,unit/3)))); double gap=unit/taps;
    unsigned attr=0;
    for (int n=0;n<m->w*m->h && !attr;++n) attr=m->texels[n]&0xB0u ? m->texels[n] : 0;
    int high=attr>>7, base=attr&48;
    int x0=(int)floor(ax+m->x0*k), x1=(int)ceil(ax+(m->x0+m->w)*k);
    int y0=(int)floor(ay+m->y0*k), y1=(int)ceil(ay+(m->y0+m->h)*k);
    p->box[0]=x0;p->box[1]=y0;p->box[2]=x1;p->box[3]=y1;
    if (x0<0)x0=0; if (x1>c->width)x1=c->width;
    if (y0<0)y0=0; if (y1>c->rows*c->scale)y1=c->rows*c->scale;
    /* Where each output column samples the drawing: the same on every row. */
    static struct { int at[TAPS]; short col; unsigned char inside; } column[4096];
    if (x1>4096) x1=4096;
    for (int x=x0;x<x1;++x) {
        double left=((x-ax)/k-m->x0)*TG2_CAR_SAMPLES;
        column[x].col=(short)(x/c->scale); column[x].inside=1;
        for (int i=0;i<taps;++i) {
            int sx=tg2_floor(left+(i+0.5)*gap);
            column[x].at[i]=sx<0 || sx>=sw ? -1 : mirror ? sw-1-sx : sx;
            column[x].inside&=column[x].at[i]>=0;
        }
    }
    for (int y=y0;y<y1;++y) {
        int row=y/c->scale;
        if (!c->row_ok[row] || y+0.5>=a->clip*c->scale) continue;
        uint32_t pal[16];
        for (int n=0;n<16;++n) pal[n]=genesis_dac_cram_to_argb(c->state[row].cram[base+(n==TG2_CAR_SHADOW?5:n)],0);
        if (a->kind==0x82 && a->guest_model>=4) pal[11]=pal[12];   /* lamps far away are white */
        double top=((y-ay)/k-m->y0)*TG2_CAR_SAMPLES;
        const unsigned char *rows[TAPS]; int whole=1;
        for (int j=0;j<taps;++j) {
            int sy=tg2_floor(top+(j+0.5)*gap);
            rows[j]=sy>=0 && sy<sh ? art->samples+(art->height?(size_t)sy*sw:0) : NULL;
            whole&=rows[j]!=NULL;
        }
        uint32_t *line=c->pixels+(size_t)y*c->stride;
        for (int x=x0;x<x1;++x) {
            int col=column[x].col; unsigned front=c->front[row][col];
            if (c->occluder[row][col] && !high) continue;
            const int *at=column[x].at;
            int tread=front==TG2_FRONT_TREAD && a->player;
            int blocked=!tread && front && front-1>=a->first_piece;
            int inside=whole && column[x].inside;
            /* Most pixels lie within one flat colour. */
            if (inside && !tread) {
                unsigned t=rows[0][at[0]]; int same=1;
                for (int j=0;j<taps && same;++j) for (int i=0;i<taps;++i) same&=rows[j][at[i]]==t;
                if (same && !t) continue;
                if (same && t!=TG2_CAR_SHADOW) {
                    if (blocked) ++p->native_blocked;
                    else { line[x]=0xFF000000u|pal[t]; ++p->pixels; }
                    continue;
                }
            }
            unsigned rgb[3]={0}, alpha=0;       /* in half samples */
            for (int j=0;j<taps;++j) {
                if (!rows[j]) continue;
                for (int i=0;i<taps;++i) {
                    if (at[i]<0) continue;
                    unsigned t=rows[j][at[i]], weight=t==TG2_CAR_SHADOW?1:2;
                    if (!t) continue;
                    if (tread && t==14) {
                        /* A groove across this native pixel, leaning outwards. */
                        double u=(x+(i+0.5)/taps)/c->scale-col-0.5, v=(y+(j+0.5)/taps)/c->scale-row-0.5;
                        if (fabs(u-(x<ax?0.5:-0.5)*v)<0.3) t=5;
                    }
                    alpha+=weight;
                    for (int ch=0;ch<3;++ch) rgb[ch]+=((pal[t]>>(ch*8))&255)*weight;
                }
            }
            if (!alpha) continue;
            if (blocked) {++p->native_blocked;continue;}
            unsigned all=2u*taps*taps, color=0xFF000000u;
            for (int ch=0;ch<3;++ch)
                color|=((rgb[ch]+((line[x]>>(ch*8))&255)*(all-alpha)+all/2)/all)<<(ch*8);
            line[x]=color; ++p->pixels;
        }
    }
}
void tg2_actors_cars(unsigned *vector, unsigned *native) { *vector=vector_cars; *native=native_cars; }
void tg2_actors_objects(unsigned *vector, unsigned *native) { *vector=vector_objects; *native=native_objects; }
void tg2_actors_crash(unsigned *crash, unsigned *roll, unsigned *dust, unsigned *native_dust, unsigned *unknown, unsigned *jump) {
    *jump=jump_frames; *unknown=unknown_frames; *crash=crash_frames[0]; *roll=crash_frames[1]; *dust=dust_drawn; *native_dust=dust_native;
}
/* At rest (depth 0) the player's car stands in front of the tunnel walls and
 * the weather, which are painted between the two calls. While the opening
 * camera closes in it is one of the distant cars. */
void tg2_actors_paint(const Tg2ActorCanvas *c, int player) {
    if (player) paint_flames(c, 1);
    else { vector_cars=0; native_cars=plane_car.unknown && plane_car.seen; }
#ifdef GEN_ENABLE_TRACE
    static int trace_checked;
    static FILE *trace;
    if (!trace_checked) {
        const char *path=getenv("TG2_ACTOR_TRACE"); trace_checked=1;
        if(path && *path) {
            trace=fopen(path,"w");
            if(trace) fprintf(trace,"frame,index,record,kind,car,level,model,path,x,y,lateral,depth,guest_scale,scale4,projection,size,promoted,fallback,pixels,identity,object,head_top,ground\n");
        }
    }
#endif
    for (unsigned i=0;i<prepared_count;++i) {
        const Tg2Actor *own=&prepared[i].actor;
        /* A tunnel's lamps hang in front of its walls, which are painted
         * between the two passes. */
        int late=own->kind==0x82 && !own->car;
        if ((late || (own->player && prepared[i].vector && own->depth<=0))!=player) continue;
        Prepared *p=&prepared[i]; p->pixels=p->native_blocked=p->pole_blocked=p->pole_overpaint=0;
        const Tg2Actor *a=&p->actor;
#ifdef GEN_ENABLE_TRACE
        if(a->fallback) {++totals.fallbacks;if(a->fallback<8)++totals.reasons[a->fallback];}
#endif
        if (!p->promoted) {
            if (a->car && p->inside) ++native_cars;
#ifdef GEN_ENABLE_TRACE
            ++totals.native;
#endif
            goto traced;
        }
#ifdef GEN_ENABLE_TRACE
        ++totals.actors;++totals.kinds[a->kind];
        totals.positions+=p->position_mismatches;
        totals.palettes+=p->palettes!=p->guest_palettes;
        totals.priorities+=p->priorities!=p->guest_priorities;
        double error=fmax(fabs(floor(a->x)-a->gx),fabs(floor(a->y)-a->gy));
        if(error>totals.floor_error)totals.floor_error=error;
#endif
        const Art *m=&art_cache[p->art], *h=p->head>=0?&art_cache[p->head]:NULL;
        double k=p->size*c->scale, ax=(a->x+c->origin)*c->scale, ay=a->y*c->scale;
        p->drawn_x=ax;p->drawn_y=ay;p->draw_origin=c->origin;p->draw_scale=c->scale;
        if (a->car) { if (p->vector) ++vector_cars; else ++native_cars; }
        if (p->head_vector) {
            /* A pole: its shaft, unless it is all head, then the head. */
            if (p->vector) paint_vector(c,p,m,p->vector,0,0);
            paint_vector(c,p,&art_cache[p->head],p->head_vector,p->head_mirror,p->head_dy);
            ++vector_objects; goto traced;
        }
        if (!a->car) { if (p->vector) ++vector_objects; else ++native_objects; }
        if (p->vector) { paint_vector(c,p,m,p->vector,p->mirror,0); goto traced; }
        double radius=fmax(1,1/k)*0.5;
        /* A compound pole: `m` is its shaft (or, alone, its head) and `h`
         * the head layered over it at a fractional offset. */
        if (h && h==m) h=NULL;
        double hdy=p->head>=0?p->head_dy:0;
        if (p->head>=0 && !h) { m=&art_cache[p->head]; }
        double mdy=p->head>=0 && !h?hdy:0;
        double bx0=m->x0, bx1=m->x0+m->w, by0=m->y0+mdy, by1=m->y0+m->h+mdy;
        if (h) { bx0=fmin(bx0,h->x0); bx1=fmax(bx1,h->x0+h->w); by0=fmin(by0,h->y0+hdy); by1=fmax(by1,h->y0+h->h+hdy); }
        int x0=(int)floor(ax+(bx0-radius)*k), x1=(int)ceil(ax+(bx1+radius)*k);
        int y0=(int)floor(ay+(by0-radius)*k), y1=(int)ceil(ay+(by1+radius)*k);
        p->box[0]=x0;p->box[1]=y0;p->box[2]=x1;p->box[3]=y1;
        if (x0<0)x0=0; if (x1>c->width)x1=c->width;
        if (y0<0)y0=0; if (y1>c->rows*c->scale)y1=c->rows*c->scale;
        for (int y=y0;y<y1;++y) {
            int row=y/c->scale;
            if (!c->row_ok[row] || y+0.5>=a->clip*c->scale) continue;
            uint32_t pal[64];
            for (int n=0;n<64;++n) pal[n]=genesis_dac_cram_to_argb(c->state[row].cram[n],0);
            double ty=(y+0.5-ay)/k-mdy-m->y0, top=ty-radius, bottom=ty+radius;
            int sy0=(int)floor(top), sy1=(int)ceil(bottom);
            if(sy0<0)sy0=0;if(sy1>m->h)sy1=m->h;
            for (int x=x0;x<x1;++x) {
                int col=x/c->scale; unsigned front=c->front[row][col];
                int blocked=front==65535 || (front && front-1>=a->first_piece);
                unsigned kind=front && front<=2048?native_kind[front-1]:0;
                int pole=kind==0xBD || kind==0x83 || kind==0x84;
                double tx=(x+0.5-ax)/k-m->x0, left=tx-radius,right=tx+radius;
                int sx0=(int)floor(left),sx1=(int)ceil(right);
                if(sx0<0)sx0=0;if(sx1>m->w)sx1=m->w;
                double rgb[3]={0}, alpha=0, area=4*radius*radius;
                for(int sy=sy0;sy<sy1;++sy) for(int sx=sx0;sx<sx1;++sx) {
                    unsigned t=m->texels[sy*m->w+sx];
                    if (!t || (c->occluder[row][col] && !(t&128))) continue;
                    double weight=(fmin(right,sx+1)-fmax(left,sx))*(fmin(bottom,sy+1)-fmax(top,sy));
                    uint32_t color=pal[t&63]; alpha+=weight;
                    for(int ch=0;ch<3;++ch) rgb[ch]+=((color>>(ch*8))&255)*weight;
                }
                if (h) {
                    /* The head over the shaft ("over" on the covered area). */
                    double hy=(y+0.5-ay)/k-hdy-h->y0, ht=hy-radius, hb=hy+radius;
                    double hx=(x+0.5-ax)/k-h->x0, hl=hx-radius, hr=hx+radius;
                    int hy0=(int)floor(ht), hy1=(int)ceil(hb), hx0=(int)floor(hl), hx1=(int)ceil(hr);
                    if(hy0<0)hy0=0;if(hy1>h->h)hy1=h->h;if(hx0<0)hx0=0;if(hx1>h->w)hx1=h->w;
                    double hrgb[3]={0}, ha=0;
                    for(int sy=hy0;sy<hy1;++sy) for(int sx=hx0;sx<hx1;++sx) {
                        unsigned t=h->texels[sy*h->w+sx];
                        if (!t || (c->occluder[row][col] && !(t&128))) continue;
                        double weight=(fmin(hr,sx+1)-fmax(hl,sx))*(fmin(hb,sy+1)-fmax(ht,sy));
                        uint32_t color=pal[t&63]; ha+=weight;
                        for(int ch=0;ch<3;++ch) hrgb[ch]+=((color>>(ch*8))&255)*weight;
                    }
                    if (ha>0) {
                        double keep=1-fmin(1,ha/area);
                        for(int ch=0;ch<3;++ch) rgb[ch]=hrgb[ch]+rgb[ch]*keep;
                        alpha=ha+alpha*keep;
                    }
                }
                if (alpha<=0)continue;
                if(blocked) {++p->native_blocked;if(pole)++p->pole_blocked;continue;}
                if(pole)++p->pole_overpaint;
                uint32_t *out=&c->pixels[(size_t)y*c->stride+x], under=*out,color=0xFF000000;
                for(int ch=0;ch<3;++ch) color|=(unsigned)fmin(255,floor((rgb[ch]+((under>>(ch*8))&255)*(area-alpha))/area+0.5))<<(ch*8);
                *out=color;++p->pixels;
            }
        }
traced:
        ;
#ifdef GEN_ENABLE_TRACE
        if(trace) fprintf(trace,"%llu,%u,%u,%u,%u,%u,%u,%u,%.8f,%.8f,%d,%.8f,%u,%u,%.8f,%.8f,%d,%u,%u,%u,%u,%.4f,%.4f\n",
            (unsigned long long)log_frame,i,a->record,a->kind,a->car,a->level,a->model,a->path,
            a->x,a->y,a->lateral,a->depth,a->scale,a->scale4,a->projection,p->size,p->promoted,a->fallback,p->pixels,a->identity,a->object,
            p->promoted&&p->head>=0?p->drawn_y+(p->head_dy+art_cache[p->head].y0)*p->size*p->draw_scale:0.0,
            p->promoted?p->drawn_y:0.0);
#endif
    }
    if (player) paint_flames(c, 0);
}
#ifdef GEN_ENABLE_TRACE
int tg2_actors_json(char *out,int cap) {
    int n=snprintf(out,cap,"[");
    for(unsigned i=0;i<prepared_count && n>0 && n<cap;++i) {
        Prepared *p=&prepared[i]; Tg2Actor *a=&p->actor;
        n+=snprintf(out+n,cap-n,"%s{\"kind\":%u,\"record\":%u,\"guest_model\":%u,\"model\":%u,\"fallback\":%u,\"promoted\":%d,\"guest\":[%d,%d],\"anchor\":[%.8f,%.8f],\"size\":%.8f,\"clip\":%d,\"first_piece\":%u,\"palette_mask\":%u,\"priority_mask\":%u,\"high\":%u,\"box\":[%d,%d,%d,%d],\"pixels\":%u,\"pieces\":%u,\"inside\":%u,\"matched\":%u,\"position_mismatches\":%u,\"guest_palette_mask\":%u,\"guest_priority_mask\":%u,\"drawn_anchor\":[%.8f,%.8f],\"draw_origin\":%d,\"draw_scale\":%d,\"native_blocked\":%u,\"pole_blocked\":%u,\"pole_overpaint\":%u,\"guest_box\":[%d,%d,%d,%d],\"projection\":%.8f,\"depth\":%.8f,\"car\":%u,\"object\":%u,\"continuous_size\":%d,\"stepped_size\":%.8f,\"compound\":%u,\"height_scale\":%.4f,\"scale\":%u}",
            i?",":"",a->kind,a->record,a->guest_model,a->model,a->fallback,p->promoted,a->gx,a->gy,a->x,a->y,p->size,a->clip,a->first_piece,p->palettes,p->priorities,a->high,p->box[0],p->box[1],p->box[2],p->box[3],p->pixels,p->pieces,p->inside,p->matched,p->position_mismatches,p->guest_palettes,p->guest_priorities,p->drawn_x,p->drawn_y,p->draw_origin,p->draw_scale,p->native_blocked,p->pole_blocked,p->pole_overpaint,p->guest_box[0],p->guest_box[1],p->guest_box[2],p->guest_box[3],a->projection,a->depth,a->car,a->object,p->continuous_size,p->stepped_size,a->compound,a->height_scale,a->scale);
    }
    if(n>0 && n<cap)n+=snprintf(out+n,cap-n,"]");
    return n;
}

int tg2_actors_stats_json(char *out,int cap) {
    int n=snprintf(out,cap,"{\"actors\":%llu,\"native\":%llu,\"fallbacks\":%llu,\"position_mismatches\":%llu,\"palette_mismatches\":%llu,\"priority_mismatches\":%llu,\"max_floor_error\":%.8f,\"fallback_reasons\":[",
        (unsigned long long)totals.actors,(unsigned long long)totals.native,(unsigned long long)totals.fallbacks,
        (unsigned long long)totals.positions,(unsigned long long)totals.palettes,(unsigned long long)totals.priorities,totals.floor_error);
    for(int i=0;i<8 && n>0 && n<cap;++i) n+=snprintf(out+n,cap-n,"%s%llu",i?",":"",(unsigned long long)totals.reasons[i]);
    if(n>0 && n<cap)n+=snprintf(out+n,cap-n,"],\"kinds\":{");
    int comma=0;
    for(int i=0;i<256 && n>0 && n<cap;++i) if(totals.kinds[i]) n+=snprintf(out+n,cap-n,"%s\"%02X\":%llu",comma++?",":"",i,(unsigned long long)totals.kinds[i]);
    if(n>0 && n<cap)n+=snprintf(out+n,cap-n,"}}");
    return n;
}

#endif
