/*
 * tg2_road_phase.h — the road's stripe phase at any view position (task 45).
 *
 * Player 1's road emitter ($0079D6) chooses, per line, one of four authored
 * atlas rows for the same perspective row: template 1 or 2 (rows k and
 * k+144, identical art, other palette bank) or template 3 or 4. The choice
 * is a pure function of the line's depth and the view position, which is
 * what moves the lane marks and ground bands. A 60 fps synthesized picture
 * recomputes that choice at its interpolated view position instead of
 * showing the nearest real picture's phase. Presentation only: the capture
 * reads guest RAM at the emitter's entry; nothing is written back.
 */
#pragma once
#include <stdint.h>

#define TG2_ROAD_PHASE_LINES 224
#define TG2_ROAD_PHASE_PATTERN 68

typedef struct Tg2RoadPhase {
    unsigned staging;                 /* $FF231A at emission (list being built) */
    uint32_t view;                    /* $FF1946: player 1 view position */
    unsigned first, limit;            /* road lines [first, limit) */
    unsigned char path;               /* 0 plain, 1 descriptor bit 3, 2 bit 4 */
    /* Phase patterns ($FF8EBC + 4*kind) of the previous, current and next
     * track segment, so a view interpolated across a segment boundary in
     * either direction still uses the authored pattern. */
    unsigned char pattern[3][TG2_ROAD_PHASE_PATTERN];
    uint16_t z[TG2_ROAD_PHASE_LINES];    /* line depth, $FF065E + 6*line */
    uint16_t base[TG2_ROAD_PHASE_LINES]; /* VSRAM B before the emitter */
    unsigned serial;
    int valid;
} Tg2RoadPhase;

/* $0079D6 pre-instruction hook: record the emitter's inputs. */
void tg2_road_phase_capture(void);
void tg2_road_phase_reset(void);
/* The newest emission into the list `shown` ($FF231E) displays, or NULL. */
const Tg2RoadPhase *tg2_road_phase_for(unsigned shown);
/* Emitter line i is screen line i + 8: the race picture's raster list starts
 * below the 8-line top band (list + $3A + 8i holds the VSRAM B shown on
 * screen line i + 8, measured with TG2_ROAD_LIST_TRACE). */
#define TG2_ROAD_PHASE_TOP 8
/* Atlas class the emitter picks for emitter line `line` at `view`: 1..4
 * (templates), or 0 when it is not a road line of this emission. */
int tg2_road_phase_class(const Tg2RoadPhase *p, uint32_t view, int line);
/* VSRAM B the emitter writes for emitter line `line` in class `cls` (1..4). */
unsigned tg2_road_phase_vsram(const Tg2RoadPhase *p, int line, int cls);
unsigned tg2_road_phase_captures(void);
unsigned tg2_road_phase_lookups(void);
unsigned tg2_road_phase_misses(void);
unsigned tg2_road_phase_last_staging(void);
unsigned tg2_road_phase_last_shown(void);
