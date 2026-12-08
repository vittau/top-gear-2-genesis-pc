/* tg2_road_phase.c — see tg2_road_phase.h and docs/tasks/45-race60-road-motion.md. */
#include "tg2_road_phase.h"
#include "tg2_memory.h"

#include <string.h>

/* A few emissions: the two displayed lists alternate, and the newest
 * emission into the shown list is the one it displays. */
#define RING 4
static Tg2RoadPhase s_ring[RING];
static unsigned s_serial, s_lookups, s_misses, s_last_staging, s_last_shown;

/* Raw-ROM sub-emitters of the three per-line jump tables ($7B08, $7CE4,
 * $7E78) and the atlas class each one writes: 1 = VSRAM B base (template 1),
 * 2 = base + $90 (template 2), 3/4 = ((base + d7) >> 1) - d7 + $120/$168
 * (templates 3/4). Checked against the disassembly at $7B88..$7C66,
 * $7D64..$7DFA and $7EF8..$7F8E. */
static int class_of(unsigned address) {
    switch (address) {
    case 0x7B88: case 0x7D64: case 0x7EF8: return 1;
    case 0x7BA4: case 0x7D84: case 0x7F18: return 2;
    case 0x7BC4: case 0x7C14: case 0x7DA8: case 0x7F3C: return 3;
    case 0x7BEC: case 0x7C3E: case 0x7DD2: case 0x7F66: return 4;
    default: return 0;
    }
}

void tg2_road_phase_reset(void) {
    memset(s_ring, 0, sizeof s_ring);
    s_serial = s_lookups = s_misses = 0;
}

/* $0079D6 (player 1's emitter entry, raw ROM 322B 94D0): every input below
 * is in RAM and the staging list's VSRAM B words still hold the perspective
 * base the sub-emitters transform. Two-player races use other emitters. */
void tg2_road_phase_capture(void) {
    if (tg2_ram16(0x189E)) return;
    Tg2RoadPhase *p = &s_ring[s_serial % RING];
    memset(p, 0, sizeof *p);
    p->staging = tg2_ram32(0x231A) & 0xFFFFFFu;
    s_last_staging = p->staging;
    p->view = tg2_ram32(0x1946);
    p->first = tg2_ram16(0x1966);
    p->limit = tg2_ram16(0x17BC);
    if (p->limit > TG2_ROAD_PHASE_LINES) p->limit = TG2_ROAD_PHASE_LINES;
    unsigned desc = tg2_ram32(0x241C) & 0xFFFFFFu;
    unsigned flags = tg2_mem16(desc + 2u) & 0xFFu;   /* descriptor byte 3 */
    p->path = flags & 8 ? 1 : flags & 16 ? 2 : 0;
    for (int n = 0; n < 3; ++n) {
        unsigned segment = ((p->view >> 16) + (unsigned)n - 1u) & 0xFFFFu;
        unsigned kind = g_ram[(0x2F4Au + segment) & 0xFFFFu];
        for (int i = 0; i < TG2_ROAD_PHASE_PATTERN; ++i)
            p->pattern[n][i] = g_ram[(0x8EBCu + 4u * kind + (unsigned)i) & 0xFFFFu];
    }
    for (unsigned line = 0; line < TG2_ROAD_PHASE_LINES; ++line) {
        p->z[line] = (uint16_t)tg2_ram16(0x065Eu + 6u * line);
        p->base[line] = (uint16_t)tg2_ram16(p->staging + 0x3Au + 8u * line);
    }
    p->serial = ++s_serial;
    p->valid = p->first < p->limit;
}

/* The displayed list pointer $FF231E takes the staging pointer's value once
 * the list is complete (measured: both alternate between $FF44EA and
 * $FF4B8A on Cologne). */
const Tg2RoadPhase *tg2_road_phase_for(unsigned shown) {
    const Tg2RoadPhase *best = NULL;
    ++s_lookups;
    s_last_shown = shown;
    for (int i = 0; i < RING; ++i) {
        const Tg2RoadPhase *p = &s_ring[i];
        if (p->valid && p->staging == (shown & 0xFFFFFFu) &&
            (!best || p->serial > best->serial))
            best = p;
    }
    if (!best) ++s_misses;
    return best;
}

/* $7A82..$7B06 and its bit-3/bit-4 twins ($7C80..$7CE2, $7E14..$7E76). */
int tg2_road_phase_class(const Tg2RoadPhase *p, uint32_t view, int line) {
    if (!p || !p->valid || line < (int)p->first || line >= (int)p->limit)
        return 0;
    unsigned segment = ((view >> 16) - (p->view >> 16) + 1u) & 0xFFFFu;
    if (segment > 2) return 0;                        /* outside the three patterns */
    const unsigned char *pattern = p->pattern[segment];
    unsigned low = view & 0xFFFFu;
    unsigned phase = (low >> 14) & 3u, position = (low >> 4) & 0x3FFu;
    unsigned z = p->z[line];
    unsigned d = (z + position) & 0xFFFFu;
    if (d & 0x8000u) d = 0x7FFFu;
    unsigned index = ((d >> 10) & 63u) + phase;
    unsigned table = p->path == 1 ? 0x7CE4u : p->path == 2 ? 0x7E78u : 0x7B08u;
    unsigned entry = pattern[index] & (p->path ? 7u : 15u);
    int cls = class_of((unsigned)tg2_mem32(table + 4u * entry) & 0xFFFFFFu);
    /* The fog/bit-4 emitters take the template 3/4 row for far lines
     * (`cmpi.w #$1100/#$a00,d0; sge d3`, a signed compare). */
    if (p->path && cls && cls <= 2 &&
        (int16_t)z >= (p->path == 1 ? 0x1100 : 0x0A00))
        cls += 2;
    return cls;
}

unsigned tg2_road_phase_vsram(const Tg2RoadPhase *p, int line, int cls) {
    unsigned base = p->base[line], d7 = (7u + (unsigned)line) & 0xFFFFu;
    unsigned far = ((((base + d7) & 0xFFFFu) >> 1) - d7) & 0xFFFFu;
    switch (cls) {
    case 1: return base;
    case 2: return (base + 0x90u) & 0xFFFFu;
    case 3: return (far + 0x120u) & 0xFFFFu;
    case 4: return (far + 0x168u) & 0xFFFFu;
    default: return base;
    }
}

unsigned tg2_road_phase_captures(void) { return s_serial; }
unsigned tg2_road_phase_lookups(void) { return s_lookups; }
unsigned tg2_road_phase_misses(void) { return s_misses; }
unsigned tg2_road_phase_last_staging(void) { return s_last_staging; }
unsigned tg2_road_phase_last_shown(void) { return s_last_shown; }
