/* Read the displayed VDP snapshot or a saved subset of its tiles. */
#pragma once
#include "tg2_memory.h"
#include "video/genesis_vdp.h"

static inline int tg2_plane_tiles(int n) { return n == 1 ? 64 : n == 3 ? 128 : 32; }

/* Each 8x8 tile has four bytes per row, high nibble first. The low 11
 * attribute bits select the tile. Palette and priority belong to the caller. */
static inline const unsigned char *tg2_tile_row(const unsigned char *vram, unsigned tile, int y) {
    return vram + (tile & 2047) * 32 + (y & 7) * 4;
}
static inline unsigned tg2_tile_texel(const unsigned char *vram, unsigned tile, int x, int y) {
    unsigned b = tg2_tile_row(vram, tile, y)[(x & 7) / 2];
    return x & 1 ? b & 15 : b >> 4;
}
static inline unsigned tg2_plane_texel(const GVDP *v, unsigned attr, int x, int y) {
    return tg2_tile_texel(v->vram, attr, attr & 0x800 ? x ^ 7 : x, attr & 0x1000 ? y ^ 7 : y);
}
/* Sprite tiles run down each column. Flip the whole sprite before indexing. */
static inline int tg2_sprite_x(unsigned attr, int x, int w) { return attr & 0x800 ? w - 1 - x : x; }
static inline int tg2_sprite_y(unsigned attr, int y, int h) { return attr & 0x1000 ? h - 1 - y : y; }
static inline unsigned tg2_sprite_tile(unsigned attr, int x, int y, int height) {
    return (attr + (x / 8) * (height / 8) + y / 8) & 2047;
}
static inline unsigned tg2_sprite_texel(const GVDP *v, unsigned attr, int x, int y, int w, int h) {
    x = tg2_sprite_x(attr, x, w);
    y = tg2_sprite_y(attr, y, h);
    return tg2_tile_texel(v->vram, tg2_sprite_tile(attr, x, y, h), x, y);
}

/* SAT entries are eight bytes. Start at entry zero. Byte 3 links to the
 * next entry (seven bits), with zero terminating the chain. Bound cycles
 * by the walk budget, independent of the largest legal link index. */
typedef struct { int link, left; } Tg2Sat;
static inline unsigned tg2_sat_entry(const GVDP *v, int link) {
    return ((v->reg[5] & 127u) << 9) + link * 8;
}
static inline int tg2_sat_link(const GVDP *v, unsigned entry) {
    return v->vram[(entry + 3) & 65535] & 127;
}
static inline void tg2_sat_advance(const GVDP *v, Tg2Sat *sat) {
    sat->link = tg2_sat_link(v, tg2_sat_entry(v, sat->link));
    sat->left = sat->link ? sat->left - 1 : 0;
}

/* Register 13 selects the table of A/B word pairs. Mode 0 uses row zero,
 * mode 2 the first line of each tile row, and modes 1 and 3 the line itself. */
static inline unsigned tg2v_hscroll_slot(const GVDP *v, int line, int plane) {
    int mode = v->reg[11] & 3;
    int y = mode == 0 ? 0 : mode == 2 ? line & ~7 : line;
    return ((v->reg[13] & 63u) << 10) + y * 4 + plane * 2;
}
static inline unsigned tg2v_hscroll(const GVDP *v, int line, int plane) {
    return tg2_word(v->vram, tg2v_hscroll_slot(v, line, plane)) & 1023;
}
