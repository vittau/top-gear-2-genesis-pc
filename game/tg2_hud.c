/* tg2_hud.c — vector race HUD at N x (docs/HIGHRES.md §16, task 46).
 *
 * Presentation only: reads the displayed VRAM, the ROM art it came from and,
 * for the circuit map, the race's own marker path table; writes host pixels.
 *
 * Shapes are convex polygons in native pixels, y down, with analytic edge
 * coverage: horizontal and vertical edges on whole pixels stay perfectly
 * sharp and corners stay corners. Nothing here filters or smooths the native
 * pixels. An outline is the same polygon with every edge moved outwards. */
#include "tg2_hud.h"
#include "tg2_actors.h"
#include "tg2_highres.h"
#include "tg2_video_reads.h"

#include "video/genesis_dac.h"
#include "video/genesis_vdp.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── ROM art ($F522..$F79A dynamic pieces, $F9xx..$FBxx static text) ─────── */
enum {
    ROM_SMALL = 0xA0D4E,        /* 8x8 "0123456789STNDRHKM/PLAUO"           */
    ROM_DIGIT = 0xA108E,        /* 8x16 digits, two blank rows first        */
    ROM_TACH = 0xA15CE,         /* 13 states x 10 tiles                      */
    ROM_NITRO = 0xA260E,        /* 10 states x 7 tiles                       */
    ROM_GEAR = 0xA2ECE,         /* 4, 5 and 6 gears x current gear, 6 tiles  */
    ROM_MARKER = 0xA400E,       /* 16x16: 1P, 2P, 1ST, 2ND, 3RD ...          */
    RAM_MAP_POINTS = 0x2554,    /* signed dx,dy per map point ($FE90)        */
    RAM_MAP_INDEX = 0x2F4A      /* track segment -> map point ($FF3E)        */
};
/* Palette-0 indices of the HUD art. */
enum { BLACK = 5, RED = 8, BLUE = 10, YELLOW = 11, WHITE = 12, GREY = 14 };

/* ── Surfaces: the native tile layout the HUD tiles belong to ────────────── */
enum { MAX_N = TG2_HIGHRES_MAX_SCALE, LEFT = 0, RIGHT, MARK_1P, MARK_1ST, SURFACES };
enum { SURF_W = 64, SURF_H = 80 };
typedef struct { unsigned char label[3], weight[3]; } Texel; /* rest is clear */
typedef struct {
    short first, w, h;          /* first tile; size in pixels               */
    Texel px[SURF_H * MAX_N][SURF_W * MAX_N];
    unsigned char tile_ok[(SURF_H / 8) * (SURF_W / 8)];
} Surface;
static Surface s_surf[SURFACES] = {
    {.first = 0x04, .w = 64, .h = 80}, {.first = 0x3D, .w = 64, .h = 80},
    {.first = 0x106, .w = 16, .h = 16}, {.first = 0x10E, .w = 16, .h = 16}};

/* Sprites that make up each side ($F958..$FAFE), column-major tiles. */
typedef struct { short tile, x, y, w, h; } Block;
static const Block k_left[] = {{0x04, 0, 0, 4, 4}, {0x14, 32, 0, 2, 4},
    {0x1C, 0, 32, 4, 3}, {0x28, 32, 32, 3, 3}, {0x31, 8, 56, 4, 3}};
static const Block k_right[] = {{0x3D, 0, 0, 4, 4}, {0x4D, 32, 0, 4, 4},
    {0x5D, 0, 32, 4, 4}, {0x6D, 32, 32, 4, 4}, {0x7D, 16, 64, 4, 2}};
/* Tile at a surface cell (-1: none) and back. */
static short s_cell_tile[SURFACES][SURF_H / 8][SURF_W / 8];
static struct { signed char surface, cx, cy; } s_tile_cell[0x116];

static void layout_init(void) {
    static int done;
    if (done) return;
    done = 1;
    memset(s_cell_tile, 0xFF, sizeof s_cell_tile);
    memset(s_tile_cell, 0xFF, sizeof s_tile_cell);
    for (int s = 0; s < SURFACES; ++s) {
        Block mark = {s_surf[s].first, 0, 0, 2, 2};
        const Block *b = s == LEFT ? k_left : s == RIGHT ? k_right : &mark;
        for (int n = s <= RIGHT ? 5 : 1; n > 0; --n, ++b)
            for (int cx = 0; cx < b->w; ++cx)
                for (int cy = 0; cy < b->h; ++cy) {
                    int t = b->tile + cx * b->h + cy;
                    s_cell_tile[s][b->y / 8 + cy][b->x / 8 + cx] = (short)t;
                    s_tile_cell[t].surface = (signed char)s;
                    s_tile_cell[t].cx = (signed char)(b->x / 8 + cx);
                    s_tile_cell[t].cy = (signed char)(b->y / 8 + cy);
                }
    }
}

/* The displayed HUD tiles of the last prepared picture. */
static unsigned char s_vram[0x116 * 32];
static int s_vram_valid;

static unsigned char native_label(int s, int x, int y) {
    int t = s_cell_tile[s][y >> 3][x >> 3];
    if (t < 0) return 0;
    return tg2_tile_texel(s_vram, t, x, y);
}
/* One 8-pixel row of a surface column against 4 ROM bytes. */
static int row_is(int s, int cx, int y, const unsigned char *rom) {
    int t = s_cell_tile[s][y >> 3][cx];
    return t >= 0 && !memcmp(tg2_tile_row(s_vram, t, y), rom, 4);
}
static int column_is(int s, int cx, int y, unsigned rom, int rows) {
    for (int i = 0; i < rows; ++i)
        if (!row_is(s, cx, y + i, &g_rom[rom + (unsigned)i * 4])) return 0;
    return 1;
}
static int column_blank(int s, int cx, int y, int rows) {
    static const unsigned char zero[4];
    for (int i = 0; i < rows; ++i)
        if (!row_is(s, cx, y + i, zero)) return 0;
    return 1;
}
static int strip_is(int s, int cx, int y, unsigned rom, int tiles) {
    for (int i = 0; i < tiles; ++i)
        if (!column_is(s, cx + i, y, rom + (unsigned)i * 32, 8)) return 0;
    return 1;
}

/* ── Polygon rasteriser ──────────────────────────────────────────────────── */

/* Glyphs are packed convex polygons: count, x,y ..., and a final 0. */
#define RECT(a, b, c, d) 4, a, b, c, b, c, d, a, d

static float s_cover[SURF_H * MAX_N][SURF_W * MAX_N];
static struct { int x0, y0, x1, y1, n, surface; } s_clip;   /* output pixels */

static void clip_to(int surface, double x0, double y0, double x1, double y1) {
    int n = tg2_highres_scale();
    s_clip.surface = surface;
    s_clip.n = n;
    s_clip.x0 = (int)(x0 * n);
    s_clip.y0 = (int)(y0 * n);
    s_clip.x1 = (int)(x1 * n);
    s_clip.y1 = (int)(y1 * n);
    for (int y = s_clip.y0; y < s_clip.y1; ++y)
        memset(&s_surf[surface].px[y][s_clip.x0], 0,
               (size_t)(s_clip.x1 - s_clip.x0) * sizeof(Texel));
}
static void cover_clear(void) {
    for (int y = s_clip.y0; y < s_clip.y1; ++y)
        memset(&s_cover[y][s_clip.x0], 0,
               (size_t)(s_clip.x1 - s_clip.x0) * sizeof(float));
}
/* How far a point is outside a convex polygon (mitred distance; <= 0 in it). */
static double polygon_distance(const float *p, int count, double x, double y) {
    double lo = 1e9, hi = -1e9;
    for (int i = 0; i < count; ++i) {
        const float *a = p + i * 2, *b = p + ((i + 1) % count) * 2;
        double dx = b[0] - a[0], dy = b[1] - a[1], len = hypot(dx, dy);
        if (len < 1e-6) continue;
        double side = (dx * (y - a[1]) - dy * (x - a[0])) / len;
        lo = fmin(lo, side);
        hi = fmax(hi, side);
    }
    return fmin(-lo, hi);                       /* either winding */
}
/* Another part of the glyph continues past corner (x, y) of part `p`, so it
 * is not a corner of the finished glyph. If its mitred tip meets the outline
 * of a separate part (the legs of M and N), it closes that gap and stays. */
static int corner_continues(const float *shape, const float *p, int count,
                            double x, double y, double tip_x, double tip_y, double grow) {
    int continues = 0;
    for (const float *q = shape; *q; q += 1 + (int)*q * 2) {
        if (q + 1 == p) continue;
        if (polygon_distance(q + 1, (int)*q, x, y) > 0.01) {
            if (polygon_distance(q + 1, (int)*q, tip_x, tip_y) < grow + 0.01) return 0;
            continue;
        }
        for (int k = 0; k < 16; ++k) {
            double sx = x + 0.2 * cos((k + 0.5) * 0.39269908), sy = y + 0.2 * sin((k + 0.5) * 0.39269908);
            continues |= polygon_distance(p, count, sx, sy) > 1e-4 && polygon_distance(q + 1, (int)*q, sx, sy) < 1e-4;
        }
    }
    return continues;
}
/* Union one convex polygon, grown by `grow` native pixels. Corners are mitred,
 * except where the glyph `shape` (or NULL) goes on: a square corner there
 * would stick out of the outline of the chamfer or curve that follows. */
static void cover_polygon(const float *shape, const float *p, int count, double ox, double oy, double grow) {
    enum { CUTS = 3 };
    double nx[24 * (CUTS + 1)], ny[24 * (CUTS + 1)], nc[24 * (CUTS + 1)], area = 0;
    double lo_x = 1e9, hi_x = -1e9, lo_y = 1e9, hi_y = -1e9;
    if (count > 24) return;
    for (int i = 0; i < count; ++i) {
        const float *a = p + i * 2, *b = p + ((i + 1) % count) * 2;
        area += (double)a[0] * b[1] - (double)b[0] * a[1];
        lo_x = fmin(lo_x, a[0]); hi_x = fmax(hi_x, a[0]);
        lo_y = fmin(lo_y, a[1]); hi_y = fmax(hi_y, a[1]);
    }
    int edges = 0;
    for (int i = 0; i < count; ++i) {
        const float *a = p + i * 2, *b = p + ((i + 1) % count) * 2;
        double dx = b[0] - a[0], dy = b[1] - a[1], len = hypot(dx, dy);
        if (len < 1e-6) continue;
        if (area < 0) len = -len;
        nx[edges] = dy / len;
        ny[edges] = -dx / len;
        nc[edges] = nx[edges] * (a[0] + ox) + ny[edges] * (a[1] + oy) + grow;
        ++edges;
    }
    for (int i = 0, sides = edges; shape && grow > 0 && sides == count && i < count; ++i) {
        const float *v = p + i * 2;
        int before = (i + count - 1) % count;
        double reach = grow / (1 + nx[before] * nx[i] + ny[before] * ny[i]);
        if (!corner_continues(shape, p, count, v[0], v[1], v[0] + (nx[before] + nx[i]) * reach,
                              v[1] + (ny[before] + ny[i]) * reach, grow)) continue;
        for (int k = 1; k <= CUTS; ++k) {       /* a round join, as tangents */
            double t = (double)k / (CUTS + 1);
            double x = nx[before] * (1 - t) + nx[i] * t, y = ny[before] * (1 - t) + ny[i] * t, len = hypot(x, y);
            if (len < 1e-6) continue;
            nx[edges] = x / len;
            ny[edges] = y / len;
            nc[edges] = nx[edges] * (v[0] + ox) + ny[edges] * (v[1] + oy) + grow;
            ++edges;
        }
    }
    /* A mitre never reaches farther than the grown bounding box. */
    lo_x += ox - grow; hi_x += ox + grow; lo_y += oy - grow; hi_y += oy + grow;
    int n = s_clip.n;
    int x0 = (int)floor(lo_x * n), x1 = (int)ceil(hi_x * n);
    int y0 = (int)floor(lo_y * n), y1 = (int)ceil(hi_y * n);
    if (x0 < s_clip.x0) x0 = s_clip.x0;
    if (x1 > s_clip.x1) x1 = s_clip.x1;
    if (y0 < s_clip.y0) y0 = s_clip.y0;
    if (y1 > s_clip.y1) y1 = s_clip.y1;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            double px = (x + 0.5) / n, py = (y + 0.5) / n;
            double d = fmax(fmax(lo_x - px, px - hi_x), fmax(lo_y - py, py - hi_y));
            for (int e = 0; e < edges; ++e)
                d = fmax(d, nx[e] * px + ny[e] * py - nc[e]);
            double c = 0.5 - d * n;
            c = c < 0 ? 0 : c > 1 ? 1 : c;
            if (c > s_cover[y][x]) s_cover[y][x] = (float)c;
        }
}
static void cover_shape(const float *shape, double ox, double oy, double grow) {
    for (const float *p = shape; *p; p += 1 + (int)*p * 2)
        cover_polygon(shape, p + 1, (int)*p, ox, oy, grow);
}
static void cover_line(double x0, double y0, double x1, double y1, double width) {
    double dx = x1 - x0, dy = y1 - y0, len = hypot(dx, dy);
    if (len < 1e-6) return;
    double hx = -dy / len * width / 2, hy = dx / len * width / 2;
    const float p[8] = {(float)(x0 + hx), (float)(y0 + hy), (float)(x1 + hx), (float)(y1 + hy),
                        (float)(x1 - hx), (float)(y1 - hy), (float)(x0 - hx), (float)(y0 - hy)};
    cover_polygon(NULL, p, 4, 0, 0, 0);
}
static void cover_disc(double x, double y, double radius) {
    int n = s_clip.n;
    for (int py = s_clip.y0; py < s_clip.y1; ++py)
        for (int px = s_clip.x0; px < s_clip.x1; ++px) {
            double d = hypot((px + 0.5) / n - x, (py + 0.5) / n - y) - radius;
            double c = 0.5 - d * n;
            c = c < 0 ? 0 : c > 1 ? 1 : c;
            if (c > s_cover[py][px]) s_cover[py][px] = (float)c;
        }
}
/* Everything between two curves of x, from x0 to x1, grown by `grow`. */
static void cover_between(double (*top)(double), double (*bottom)(double),
                          double x0, double x1, double grow) {
    int n = s_clip.n;
    for (int x = s_clip.x0; x < s_clip.x1; ++x) {
        double px = (x + 0.5) / n, in = fmax(x0, fmin(x1, px)), e = 0.25 / n;
        double side = fmax(x0 - px, px - x1);
        double t = top(in), b = bottom(in);
        double kt = hypot(1, (top(fmin(x1, in + e)) - top(fmax(x0, in - e))) / (2 * e));
        double kb = hypot(1, (bottom(fmin(x1, in + e)) - bottom(fmax(x0, in - e))) / (2 * e));
        for (int y = s_clip.y0; y < s_clip.y1; ++y) {
            double py = (y + 0.5) / n;
            double d = fmax(side, fmax((t - py) / kt, (py - b) / kb)) - grow;
            double c = 0.5 - d * n;
            c = c < 0 ? 0 : c > 1 ? 1 : c;
            if (c > s_cover[y][x]) s_cover[y][x] = (float)c;
        }
    }
}
/* Composite the gathered coverage as one layer of a palette index. */
static void ink(unsigned label) {
    for (int y = s_clip.y0; y < s_clip.y1; ++y)
        for (int x = s_clip.x0; x < s_clip.x1; ++x) {
            float c = s_cover[y][x];
            if (c <= 0) continue;
            Texel *t = &s_surf[s_clip.surface].px[y][x];
            int slot = -1, low = 0;
            for (int i = 0; i < 3; ++i) {
                t->weight[i] = (unsigned char)(t->weight[i] * (1 - c) + 0.5f);
                if (t->weight[i] && t->label[i] == label) slot = i;
                if (t->weight[i] < t->weight[low]) low = i;
            }
            if (slot < 0) {
                slot = low;
                t->weight[slot] = 0;
                t->label[slot] = (unsigned char)label;
            }
            int w = t->weight[slot] + (int)(c * 255 + 0.5f);
            t->weight[slot] = (unsigned char)(w > 255 ? 255 : w);
        }
    cover_clear();
}
/* The game's lettering: 1 px outline, a second dark row below, then ink. */
static void letter(const float *shape, double x, double y, unsigned fill,
                   unsigned outline, int shadow) {
    cover_shape(shape, x, y, 1);
    if (shadow) cover_shape(shape, x + 0.5, y + 1.5, 0.5);
    ink(outline);
    cover_shape(shape, x, y, 0);
    ink(fill);
}

/* ── Lettering ───────────────────────────────────────────────────────────── */

/* Small face: 8x8 cell, ink x 1..7, y 1..6. */
#define S_UL 6, 1, 2, 2, 1, 3, 1, 3, 4, 2, 4, 1, 3
#define S_UR 6, 5, 1, 6, 1, 7, 2, 7, 3, 6, 4, 5, 4
#define S_LL 6, 2, 3, 3, 3, 3, 6, 2, 6, 1, 5, 1, 4
#define S_LR 6, 5, 3, 6, 3, 7, 4, 7, 5, 6, 6, 5, 6
#define S_L 6, 1, 2, 2, 1, 3, 1, 3, 6, 2, 6, 1, 5
#define S_R 6, 5, 1, 6, 1, 7, 2, 7, 5, 6, 6, 5, 6
static const float k_s0[] = {S_L, S_R, RECT(2, 1, 6, 2), RECT(2, 5, 6, 6), 0};
static const float k_s1[] = {5, 3, 1, 4, 1, 4, 3, 2, 3, 2, 2, RECT(3, 1, 5, 6), RECT(1, 5, 7, 6), 0};
static const float k_s2[] = {RECT(1, 1, 6, 2), S_UR, RECT(2, 3, 6, 4),
                             5, 2, 3, 3, 3, 3, 6, 1, 6, 1, 4, RECT(1, 5, 7, 6), 0};
static const float k_s3[] = {RECT(1, 1, 6, 2), S_UR, RECT(2, 3, 6, 4), S_LR, RECT(1, 5, 6, 6), 0};
static const float k_s4[] = {RECT(1, 1, 3, 5), RECT(1, 4, 7, 5), RECT(4, 3, 6, 6), 0};
static const float k_s5[] = {RECT(1, 1, 7, 2), RECT(1, 1, 3, 4), RECT(1, 3, 6, 4), S_LR, RECT(1, 5, 6, 6), 0};
static const float k_s6[] = {S_L, RECT(2, 1, 7, 2), RECT(2, 3, 6, 4), S_LR, RECT(2, 5, 6, 6), 0};
static const float k_s7[] = {RECT(1, 1, 7, 2),
                             6, 5.4f, 1.5f, 7, 1.5f, 7, 2.6f, 5, 5, 5, 6, 3, 6, 4, 3, 6, 3, 4.4f, 5, 4.4f, 5, 6, 0};
static const float k_s8[] = {S_UL, S_UR, S_LL, S_LR, RECT(2, 1, 6, 2), RECT(2, 3, 6, 4), RECT(2, 5, 6, 6), 0};
static const float k_s9[] = {S_UL, 5, 5, 1, 6, 1, 7, 2, 7, 6, 5, 6, RECT(2, 1, 6, 2), RECT(2, 3, 6, 4), 0};
static const float k_sS[] = {S_UL, RECT(2, 1, 7, 2), RECT(2, 3, 6, 4), S_LR, RECT(1, 5, 6, 6), 0};
static const float k_sT[] = {RECT(1, 1, 7, 2), RECT(3, 1, 5, 6), 0};
static const float k_sN[] = {RECT(1, 1, 3, 6), RECT(5, 1, 7, 6), 4, 1, 1, 3, 1, 7, 6, 5, 6, 0};
static const float k_sD[] = {RECT(1, 1, 3, 6), S_R, RECT(1, 1, 6, 2), RECT(1, 5, 6, 6), 0};
static const float k_sR[] = {RECT(1, 1, 3, 6), RECT(1, 1, 6, 2), RECT(1, 3, 6, 4), S_UR,
                             5, 5, 3, 6, 3, 7, 4, 7, 6, 5, 6, 0};
static const float k_sH[] = {RECT(1, 1, 3, 6), RECT(5, 1, 7, 6), RECT(1, 3, 7, 4), 0};
static const float k_sK[] = {RECT(1, 1, 3, 6), 5, 2.5f, 3, 5, 1, 7, 1, 4.2f, 4, 2.5f, 4,
                             5, 2.5f, 3, 4.2f, 3, 7, 6, 5, 6, 2.5f, 4, 0};
static const float k_sM[] = {RECT(1, 1, 3, 6), RECT(5, 1, 7, 6), 4, 1, 1, 3, 1, 4.9f, 3.2f, 3.1f, 3.2f,
                             4, 5, 1, 7, 1, 4.9f, 3.2f, 3.1f, 3.2f, 0};
static const float k_sSlash[] = {4, 5, 1, 7, 1, 3, 6, 1, 6, 0};
static const float k_sP[] = {RECT(1, 1, 3, 6), RECT(1, 1, 6, 2), RECT(1, 3, 6, 4), S_UR, 0};
static const float k_sL[] = {RECT(1, 1, 3, 6), RECT(1, 5, 7, 6), 0};
static const float k_sA[] = {5, 1, 2, 2, 1, 3, 1, 3, 6, 1, 6, 5, 5, 1, 6, 1, 7, 2, 7, 6, 5, 6,
                             RECT(2, 1, 6, 2), RECT(1, 3, 7, 4), 0};
static const float k_sU[] = {5, 1, 1, 3, 1, 3, 6, 2, 6, 1, 5, 5, 5, 1, 7, 1, 7, 5, 6, 6, 5, 6,
                             RECT(2, 5, 6, 6), 0};
static const float *const k_small[] = {k_s0, k_s1, k_s2, k_s3, k_s4, k_s5, k_s6, k_s7, k_s8, k_s9,
    k_sS, k_sT, k_sN, k_sD, k_sR, k_sH, k_sK, k_sM, k_sSlash, k_sP, k_sL, k_sA, k_sU, k_s0};
enum { SMALL_COUNT = sizeof k_small / sizeof *k_small };

/* Tall face: 8x14, ink x 1..7, y 1..12. */
#define B_R 6, 5, 1, 6, 1, 7, 2, 7, 11, 6, 12, 5, 12
#define B_HOOK_T 5, 1, 2, 2, 1, 3, 1, 3, 3, 1, 3
#define B_HOOK_B 5, 1, 9, 3, 9, 3, 12, 2, 12, 1, 11
#define B_TOP RECT(2, 1, 6, 2)
#define B_BOTTOM RECT(2, 10, 6, 12)
#define B_LR 6, 5, 5, 6, 5, 7, 6, 7, 11, 6, 12, 5, 12
static const float k_b0[] = {6, 1, 2, 2, 1, 3, 1, 3, 12, 2, 12, 1, 11, B_R, B_TOP, B_BOTTOM, 0};
static const float k_b1[] = {5, 3, 1, 4, 1, 4, 3, 2, 3, 2, 2, RECT(3, 1, 5, 11), RECT(1, 10, 7, 12), 0};
static const float k_b2[] = {B_HOOK_T, B_TOP, 5, 5, 1, 6, 1, 7, 2, 7, 5.2f, 5, 5.2f,
                             6, 5, 4.6f, 7, 4.6f, 7, 5.2f, 3.2f, 10.5f, 1, 10.5f, 1, 10, RECT(1, 10, 7, 12), 0};
static const float k_b3[] = {B_HOOK_T, B_TOP, B_R, RECT(3, 5, 6, 7), B_HOOK_B, B_BOTTOM, 0};
static const float k_b4[] = {RECT(1, 1, 3, 8), RECT(1, 7, 7, 8), RECT(4, 5, 6, 12), 0};
static const float k_b5[] = {RECT(1, 1, 7, 2), RECT(1, 1, 3, 6), 6, 1, 5, 6, 5, 7, 6, 7, 7, 2, 7, 1, 6,
                             B_LR, B_HOOK_B, B_BOTTOM, 0};
static const float k_b6[] = {4, 4, 1, 6, 1, 3, 5.6f, 1, 5.6f, 5, 1, 5.4f, 3, 5.4f, 3, 12, 2, 12, 1, 11,
                             RECT(2, 5, 6, 7), B_LR, B_BOTTOM, 0};
static const float k_b7[] = {RECT(1, 1, 7, 2), 5, 5, 1.5f, 7, 1.5f, 7, 3.6f, 4, 8, 2, 7, RECT(2, 7, 4, 12), 0};
static const float k_b8[] = {6, 1, 2, 2, 1, 3, 1, 3, 6, 2, 6, 1, 5, 6, 5, 1, 6, 1, 7, 2, 7, 5, 6, 6, 5, 6,
                             6, 2, 6, 3, 6, 3, 12, 2, 12, 1, 11, 1, 7, 6, 5, 6, 6, 6, 7, 7, 7, 11, 6, 12, 5, 12,
                             B_TOP, RECT(2, 5, 6, 7), B_BOTTOM, 0};
static const float k_b9[] = {6, 1, 2, 2, 1, 3, 1, 3, 7, 2, 7, 1, 6, 5, 5, 1, 6, 1, 7, 2, 7, 7.6f, 5, 7.6f,
                             B_TOP, RECT(2, 5, 6, 7), 6, 5, 7, 7, 7, 7, 7.6f, 4, 12, 2, 12, 2, 11, 0};
static const float *const k_big[10] = {k_b0, k_b1, k_b2, k_b3, k_b4, k_b5, k_b6, k_b7, k_b8, k_b9};

/* Map markers: number, 8 px tall (ink y 7..15), and its 1 px suffix. */
static const float k_m1[] = {5, 3, 7, 4, 7, 4, 9, 2, 9, 2, 8, RECT(3, 7, 5, 15), RECT(1, 14, 7, 15), 0};
static const float k_m2[] = {5, 1, 8, 2, 7, 3, 7, 3, 9, 1, 9, RECT(2, 7, 5, 8), 5, 4, 7, 5, 7, 6, 8, 6, 10, 4, 10,
                             6, 4, 9.6f, 6, 9.6f, 6, 10, 3, 13.4f, 1, 13.4f, 1, 13, RECT(1, 13, 3, 15), RECT(1, 14, 6, 15), 0};
static const float k_m3[] = {5, 1, 8, 2, 7, 3, 7, 3, 9, 1, 9, RECT(2, 7, 5, 8),
                             6, 4, 7, 5, 7, 6, 8, 6, 10, 5, 11, 4, 11, RECT(3, 10, 5, 12),
                             6, 4, 11, 5, 11, 6, 12, 6, 14, 5, 15, 4, 15, 5, 1, 13, 3, 13, 3, 15, 2, 15, 1, 14,
                             RECT(2, 14, 5, 15), 0};
static const float k_mP[] = {RECT(0, 10, 1, 15), RECT(0, 10, 3, 11), RECT(0, 12, 3, 13), RECT(2, 10, 3, 13), 0};
static const float k_mS[] = {RECT(0, 10, 3, 11), RECT(0, 10, 1, 13), RECT(0, 12, 3, 13), RECT(2, 12, 3, 15), RECT(0, 14, 3, 15), 0};
static const float k_mT[] = {RECT(0, 10, 3, 11), RECT(1, 10, 2, 15), 0};
static const float k_mN[] = {RECT(0, 10, 1, 15), RECT(3, 10, 4, 15), 4, 0, 10, 1.2f, 10, 4, 15, 2.8f, 15, 0};
static const float k_mD[] = {RECT(0, 10, 1, 15), 4, 0, 10, 2, 10, 3, 11, 0, 11, 4, 0, 14, 3, 14, 2, 15, 0, 15, RECT(2, 11, 3, 14), 0};
static const float k_mR[] = {RECT(0, 10, 1, 15), RECT(0, 10, 3, 11), RECT(2, 10, 3, 13), RECT(0, 12, 3, 13),
                             4, 1, 13, 2, 13, 3, 15, 2, 15, 0};

/* ── Pieces ──────────────────────────────────────────────────────────────── */

/* Which vector each piece of the current surfaces shows; -1 = native. */
enum { PIECES = 40 };
static int s_state[PIECES];
static unsigned s_native_pieces, s_drawn_tiles, s_pictures;

/* Rows of each cell a piece accounts for. Whatever a cell shows outside its
 * pieces must be blank, or the whole tile stays native. */
static unsigned char s_owned[SURFACES][SURF_H][SURF_W / 8];
static void own_area(int s, int x, int y, int w, int h, int ok) {
    for (int row = y; row < y + h; ++row)
        for (int cx = x >> 3; cx <= (x + w - 1) >> 3; ++cx) {
            s_owned[s][row][cx] = 1;
            if (!ok) s_surf[s].tile_ok[(row >> 3) * (SURF_W / 8) + cx] = 0;
        }
}
static void check_unowned(void) {
    for (int s = 0; s < SURFACES; ++s)
        for (int row = 0; row < s_surf[s].h; ++row)
            for (int cx = 0; cx < s_surf[s].w / 8; ++cx)
                if (!s_owned[s][row][cx] && s_cell_tile[s][row >> 3][cx] >= 0 && !column_blank(s, cx, row, 1))
                    s_surf[s].tile_ok[(row >> 3) * (SURF_W / 8) + cx] = 0;
}
/* Returns 1 when the piece must be redrawn. */
static int piece(int id, int state, int s, int x, int y, int w, int h) {
    int changed = state >= 0 && s_state[id] != state;
    s_state[id] = state;
    own_area(s, x, y, w, h, state >= 0);
    if (state < 0) ++s_native_pieces;
    if (changed) {
        clip_to(s, x, y, x + w, y + h);
        cover_clear();
    }
    return changed;
}
static void small_piece(int id, int s, int cx, int y) {
    int state = column_blank(s, cx, y, 8) ? 99 : -1;
    for (int i = 0; state < 0 && i < SMALL_COUNT; ++i)
        if (column_is(s, cx, y, ROM_SMALL + (unsigned)i * 32, 8)) state = i;
    if (piece(id, state, s, cx * 8, y, 8, 8) && state != 99)
        letter(k_small[state], cx * 8, y, WHITE, BLACK, 1);
}
/* `y` is the glyph cell's top; its art starts there (14 rows). */
static void big_piece(int id, int s, int cx, int y) {
    int state = column_blank(s, cx, y, 14) ? 99 : -1;
    for (int i = 0; state < 0 && i < 10; ++i)
        if (column_is(s, cx, y, ROM_DIGIT + 8 + (unsigned)i * 64, 14)) state = i;
    if (piece(id, state, s, cx * 8, y, 8, 14) && state != 99)
        letter(k_big[state], cx * 8, y, WHITE, BLACK, 1);
}

/* Rev counter: twelve bars between two curves that flatten at x = 28. */
static double tach_top(double x) { return x >= 28 ? 0 : 13 * pow((28 - x) / 28, 1.45); }
static double tach_bottom(double x) { return x >= 27 ? 8 : 8 + 13 * pow((27 - x) / 26, 1.4); }
static void tach_draw(int lit) {
    /* Lit colours come from the displayed tiles; the shape never changes. */
    static const unsigned char probe_y[12] = {16, 12, 9, 7, 6, 5, 4, 4, 4, 4, 4, 4};
    cover_between(tach_top, tach_bottom, 0, 48, 0);
    ink(BLACK);
    for (int k = 0; k < 12; ++k) {
        double x0 = 1 + 4 * k;
        cover_between(tach_top, tach_bottom, x0 - 1, k == 11 ? 48 : x0 + 4, -1);
        ink(k < lit ? native_label(LEFT, 2 + 4 * k, probe_y[k]) : GREY);
    }
}

static void tach_piece(int id) {
    int state = -1, lit = 0;
    for (int f = 0; state < 0 && f < 13; ++f) {
        /* $F5C4..$F5F4: four 2-tile and two 1-tile transfers per state. */
        static const struct { unsigned char cx, y, tiles, rows; } part[6] =
            {{0, 8, 2, 16}, {1, 0, 2, 16}, {2, 0, 2, 16}, {3, 0, 2, 10}, {4, 0, 1, 8}, {5, 0, 1, 8}};
        unsigned rom = ROM_TACH + (unsigned)f * 0x140;
        int ok = 1;
        for (int i = 0; ok && i < 6; ++i) {
            ok = column_is(LEFT, part[i].cx, part[i].y, rom, part[i].rows);
            rom += part[i].tiles * 32u;
        }
        if (ok) state = f;
    }
    lit = state;
    /* The speed digits own columns 3..5 from row 10 down. */
    own_area(LEFT, 24, 0, 24, 10, state >= 0);
    if (!piece(id, state, LEFT, 0, 0, 24, 24)) return;
    for (int part = 0; part < 2; ++part) {
        if (part) { clip_to(LEFT, 24, 0, 48, 10); cover_clear(); }
        tach_draw(lit);
    }
}
static void nitro_piece(int id) {
    int state = -1;
    for (int f = 0; state < 0 && f < 10; ++f)
        if (strip_is(LEFT, 0, 32, ROM_NITRO + (unsigned)f * 0xE0, 7)) state = f;
    if (!piece(id, state, LEFT, 0, 32, 56, 8)) return;
    static const float plate[] = {4, 5.5f, 1, 16.5f, 1, 10.5f, 7, -0.5f, 7, 0};
    static const float n[] = {4, 6.5f, 2, 8.5f, 2, 4.5f, 6, 2.5f, 6, 4, 11.5f, 2, 13.5f, 2, 9.5f, 6, 7.5f, 6,
                              4, 6.5f, 2, 8.7f, 2, 9.5f, 6, 7.3f, 6, 0};
    static const float dark[] = {4, 18.5f, 1, 21.5f, 1, 15.5f, 7, 12.5f, 7, 0};
    static const float bar[] = {4, 18.5f, 1, 19.6f, 1, 13.6f, 7, 12.5f, 7, 0};
    cover_shape(plate, 0, 32, 0);
    for (int i = 0; i < state; ++i) cover_shape(dark, 4 * i, 32, 0);
    ink(BLACK);
    cover_shape(n, 0, 32, 0);
    for (int i = 0; i < state; ++i) cover_shape(bar, 4 * i, 32, 0);
    ink(BLUE);
}

/* The gear row has its own 1, 2 and 3, one pixel lower in the tile. */
#define G_HOOK 5, 1, 2, 2, 1, 3, 1, 3, 3, 1, 3
static const float k_g1[] = {5, 3, 1, 4, 1, 4, 3, 1, 3, 1, 2, RECT(3, 1, 5, 6), 0};
static const float k_g2[] = {G_HOOK, RECT(2, 1, 6, 2), 5, 5, 1, 6, 1, 7, 2, 7, 3, 5, 3,
                             4, 5, 2.5f, 7, 2.8f, 3.8f, 5.5f, 1.8f, 5.5f, RECT(1, 5, 7, 6), 0};
static const float k_g3[] = {G_HOOK, RECT(2, 1, 6, 2), S_UR, RECT(4, 3, 6, 4), S_LR, RECT(2, 5, 6, 6),
                             5, 1, 4, 3, 4, 3, 6, 2, 6, 1, 5, 0};
static const float *const k_gear[6] = {k_g1, k_g2, k_g3, k_s4, k_s5, k_s6};
static void gear_piece(int id) {
    int state = -1;
    for (int f = 0; state < 0 && f < 15; ++f)
        if (strip_is(LEFT, 0, 48, ROM_GEAR + (unsigned)f * 0xC0, 6)) state = f;
    if (!piece(id, state, LEFT, 0, 48, 48, 8)) return;
    int gears = state < 4 ? 4 : state < 9 ? 5 : 6;
    int current = state - (gears == 4 ? 0 : gears == 5 ? 4 : 9);
    int x0 = 8 - 4 * (gears - 4);
    for (int i = 0; i < gears; ++i)
        cover_shape(k_gear[i], x0 + 8 * i + (i == 0), 49, 1);
    ink(BLACK);
    for (int i = 0; i < gears; ++i) {
        cover_shape(k_gear[i], x0 + 8 * i + (i == 0), 49, 0);
        ink(i == current ? WHITE : GREY);
    }
}

/* A body contour (its upper half, x growing), mirrored on y = 11. */
static const float (*s_contour)[2];
static double contour_top(double x) {
    const float (*p)[2] = s_contour;
    x -= 8;
    while (x > p[1][0] && p[1][1] < 11) ++p;
    double k = p[1][0] > p[0][0] ? (p[1][1] - p[0][1]) / (p[1][0] - p[0][0]) : 0;
    return 56 + p[0][1] + k * fmax(0, fmin(x, p[1][0]) - p[0][0]);
}
static double contour_bottom(double x) { return 134 - contour_top(x); }
static void car_fill(const float (*top)[2], int points) {
    s_contour = top;
    cover_between(contour_top, contour_bottom, top[0][0] + 8, top[points - 1][0] + 8, 0);
}

/* Damage diagram: four zones, each with its own displayed colour. */
static void car_piece(int id) {
    int state = -1;
    int zone[4] = {0};
    for (int z = 0; z < 4; ++z) {
        /* $FC6E rear/front column, $FD0A upper and $FD64 lower middle. */
        static const struct { unsigned rom; unsigned char size, tiles, at[4][2]; } part[4] = {
            {0xA3B8E, 0x60, 3, {{1, 56}, {1, 64}, {1, 72}}}, {0xA3A0E, 0x60, 3, {{4, 56}, {4, 64}, {4, 72}}},
            {0xA3D0E, 0x80, 4, {{2, 56}, {2, 64}, {3, 56}, {3, 64}}}, {0xA3F0E, 0x40, 2, {{2, 72}, {3, 72}}}};
        zone[z] = -1;
        for (int d = 0; zone[z] < 0 && d < 4; ++d) {
            int ok = 1;
            for (int i = 0; ok && i < part[z].tiles; ++i)
                ok = column_is(LEFT, part[z].at[i][0], part[z].at[i][1],
                               part[z].rom + (unsigned)(d * part[z].size + i * 32), 8);
            if (ok) zone[z] = d;
        }
        if (zone[z] < 0) break;
    }
    if (zone[0] >= 0 && zone[1] >= 0 && zone[2] >= 0 && zone[3] >= 0)
        state = zone[0] | zone[1] << 2 | zone[2] << 4 | zone[3] << 6;
    if (!piece(id, state, LEFT, 8, 56, 32, 24)) return;
    static const unsigned char colour[4] = {9, YELLOW, RED, BLACK};
    /* Upper contours of the bodywork and of its inside, mirrored on y = 11. */
    enum { TOPS = 10 };
    static const float outer[TOPS][2] = {{1, 3}, {10.4f, 3}, {11.6f, 4}, {18.4f, 4}, {19.6f, 3}, {25.6f, 3},
                                         {28.2f, 4.7f}, {30.2f, 7}, {31, 9.6f}, {31, 11}};
    static const float inner[TOPS][2] = {{3, 4.25f}, {10, 4.25f}, {11.2f, 5.25f}, {18.8f, 5.25f}, {20, 4.25f},
                                         {25.1f, 4.3f}, {27, 5.8f}, {28.4f, 7.7f}, {29, 9.8f}, {29, 11}};
    static const float edge[TOPS][2] = {{0, 2}, {10.8f, 2}, {12, 3}, {18, 3}, {19.2f, 2}, {25.9f, 2},
                                        {28.8f, 3.9f}, {31.1f, 6.6f}, {32, 9.5f}, {32, 11}};
    static const struct { float x0, y0, x1, y1; } area[4] =
        {{0, 0, 8, 24}, {24, 0, 32, 24}, {8, 0, 24, 11}, {8, 11, 24, 24}};
    car_fill(edge, TOPS);
    ink(BLACK);
    for (int z = 0; z < 4; ++z) {
        /* The zones meet on tile edges: clip each to its own tiles. */
        s_clip.x0 = (int)(area[z].x0 + 8) * s_clip.n; s_clip.x1 = (int)(area[z].x1 + 8) * s_clip.n;
        s_clip.y0 = (int)(area[z].y0 + 56) * s_clip.n; s_clip.y1 = (int)(area[z].y1 + 56) * s_clip.n;
        car_fill(outer, TOPS);
        ink(colour[zone[z]]);
    }
    s_clip.x0 = 8 * s_clip.n; s_clip.x1 = 40 * s_clip.n;
    s_clip.y0 = 56 * s_clip.n; s_clip.y1 = 80 * s_clip.n;
    car_fill(inner, TOPS);
    ink(BLACK);
    /* Cabin, screens and wings. */
    static const float frame[][4] = {{9.5f, 6, 9.5f, 16}, {19.5f, 6, 19.5f, 16}, {22.5f, 6, 22.5f, 16},
        {9, 6.5f, 23, 6.5f}, {9, 15.5f, 23, 15.5f}, {4.5f, 6, 4.5f, 16}, {4, 6.4f, 9.5f, 8.6f}, {4, 15.6f, 9.5f, 13.4f},
        {23, 4.3f, 22.3f, 6.5f}, {23, 17.7f, 22.3f, 15.5f}};
    for (unsigned i = 0; i < sizeof frame / sizeof *frame; ++i)
        cover_line(frame[i][0] + 8, frame[i][1] + 56, frame[i][2] + 8, frame[i][3] + 56, 1);
    ink(GREY);
}

/* ── Circuit map ─────────────────────────────────────────────────────────── */

/* The native map is a 3-pixel brush along the path the "1P" marker follows
 * (raster: 3 = certainly road, 1 = brush corner, road or not). The path is
 * drawn as one line; its integer points only bound where it may go. */
enum { MAP_MAX = 512, MAP_H = 48 };
static int map_path(double out[MAP_MAX][2], unsigned char raster[MAP_H][SURF_W]) {
    int count = 0, last = -1;
    memset(raster, 0, MAP_H * SURF_W);
    for (int i = 0; i < 512; ++i) {
        int k = g_ram[RAM_MAP_INDEX + i];
        if (k < last) break;
        if (k == last) continue;
        for (int n = last < 0 ? k : last + 1; n <= k; ++n) {
            int x = (signed char)g_ram[RAM_MAP_POINTS + n * 2];
            int y = (signed char)g_ram[RAM_MAP_POINTS + n * 2 + 1] + 1;
            if (x < 1 || x > SURF_W - 2 || y < 2 || y >= MAP_H - 1) return 0;
            for (int dy = -2; dy <= 0; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    raster[y + dy][x + dx] |= dx && dy != -1 ? 1 : 3;
            if (count && out[count - 1][0] == x + 0.5 && out[count - 1][1] == y - 0.5) continue;
            if (count == MAP_MAX) return 0;
            out[count][0] = x + 0.5;
            out[count++][1] = y - 0.5;
        }
        last = k;
    }
    return count >= 16 ? count : 0;
}
static void map_piece(int id) {
    static double path[MAP_MAX][2], own[MAP_MAX][2];
    static unsigned char raster[MAP_H][SURF_W];
    int count = map_path(path, raster), state = -1, line = 0, wrong = 0;
    double start_x = 0, start_y = 0;
    int start = 0;
    for (int y = 0; count && y < MAP_H; ++y)
        for (int x = 0; x < SURF_W; ++x) {
            int c = native_label(RIGHT, x, y);
            int road = c && c != BLACK;
            line += road;
            wrong += road ? !raster[y][x] : raster[y][x] == 3;
            if (road && c != YELLOW) { start_x += x + 0.5; start_y += y + 0.5; ++start; }
        }
    /* The start line itself bridges the path's two ends. */
    if (count && line && wrong * 12 <= line) {
        unsigned hash = 2166136261u;
        for (int i = 0; i < count; ++i)
            hash = (hash ^ (unsigned)(path[i][0] * 2) ^ (unsigned)(path[i][1] * 512)) * 16777619u;
        state = (int)(hash & 0x7FFFFFFF);
    }
    if (!piece(id, state, RIGHT, 0, 0, 64, MAP_H)) return;
    memcpy(own, path, sizeof own);
    static float room[MAP_MAX][2];
    for (int a = 0; a < 2; ++a)
        for (int i = 0; i < count; ++i) {
            /* A long run on one pixel row or column is an authored straight. */
            int run = 1;
            for (int k = 1; k < 9 && own[(i + k) % count][a] == own[i][a]; ++k) ++run;
            for (int k = 1; k < 9 && own[(i + count - k) % count][a] == own[i][a]; ++k) ++run;
            room[i][a] = run >= 9 ? 0 : 0.6f;
        }
    /* Pull the closed path taut inside half a pixel around its points: true
     * straights become straight and the pixel staircase disappears. Long
     * horizontal and vertical straights do not move at all. */
    for (int pass = 0; pass < 600; ++pass)
        for (int i = 0; i < count; ++i)
            for (int a = 0; a < 2; ++a) {
                double q = (path[(i + count - 1) % count][a] + path[(i + 1) % count][a]) / 2;
                path[i][a] = fmax(own[i][a] - room[i][a], fmin(own[i][a] + room[i][a], q));
            }
    for (int layer = 0; layer < 2; ++layer) {
        double dy = layer ? 0 : 1;
        for (int i = 0; i < count; ++i) {
            const double *a = path[i], *b = path[(i + 1) % count];
            cover_line(a[0], a[1] + dy, b[0], b[1] + dy, 3);
        }
        /* Round joins: small discs, clipped to their own box for cost. */
        int x0 = s_clip.x0, x1 = s_clip.x1, y0 = s_clip.y0, y1 = s_clip.y1, n = s_clip.n;
        for (int i = 0; i < count; ++i) {
            s_clip.x0 = (int)fmax(x0, (path[i][0] - 2) * n); s_clip.x1 = (int)fmin(x1, (path[i][0] + 2) * n + 1);
            s_clip.y0 = (int)fmax(y0, (path[i][1] + dy - 2) * n); s_clip.y1 = (int)fmin(y1, (path[i][1] + dy + 2) * n + 1);
            cover_disc(path[i][0], path[i][1] + dy, 1.5);
        }
        s_clip.x0 = x0; s_clip.x1 = x1; s_clip.y0 = y0; s_clip.y1 = y1;
        ink(layer ? YELLOW : BLACK);
    }
    if (start) {
        start_x /= start; start_y /= start;
        int best = 0;
        for (int i = 1; i < count; ++i)
            if (hypot(path[i][0] - start_x, path[i][1] - start_y) <
                hypot(path[best][0] - start_x, path[best][1] - start_y)) best = i;
        const double *a = path[(best + count - 2) % count], *b = path[(best + 2) % count];
        double len = hypot(b[0] - a[0], b[1] - a[1]);
        if (len > 0) {
            double ux = (b[0] - a[0]) / len * 1.4, uy = (b[1] - a[1]) / len * 1.4;
            cover_line(path[best][0] - ux, path[best][1] - uy, path[best][0] + ux, path[best][1] + uy, 3);
            ink(RED);
        }
    }
}

static void marker_piece(int id, int s) {
    static const signed char known[] = {0, 2, 3, 4};
    int state = -1;
    for (unsigned k = 0; state < 0 && k < sizeof known; ++k) {
        unsigned rom = ROM_MARKER + (unsigned)known[k] * 128;
        if (column_is(s, 0, 0, rom, 16) && column_is(s, 1, 0, rom + 64, 16)) state = known[k];
    }
    if (!piece(id, state, s, 0, 0, 16, 16)) return;
    cover_disc(11.5, 5.5, 2.5);
    ink(BLACK);
    int player = state == 0;
    unsigned edge = player ? WHITE : BLACK, fill = player ? 3 : WHITE;
    static const struct { const float *number, *a, *b; signed char nx, ax, bx; } text[] = {
        {k_m1, k_mP, NULL, 2, 10, 0}, {0}, {k_m1, k_mS, k_mT, 0, 8, 12},
        {k_m2, k_mN, k_mD, 0, 7, 12}, {k_m3, k_mR, k_mD, 0, 8, 12}};
    for (int layer = 0; layer < 2; ++layer) {
        double grow = layer ? 0 : 1;
        cover_shape(text[state].number, text[state].nx, 0, grow);
        cover_shape(text[state].a, text[state].ax, 0, grow);
        if (text[state].b) cover_shape(text[state].b, text[state].bx, 0, grow);
        ink(layer ? fill : edge);
    }
}

/* ── Interface ───────────────────────────────────────────────────────────── */

enum { MAX_NOTES = 256 };
typedef struct { short tile, x, y; } Note;
static Note s_note[MAX_NOTES];
static int s_notes;

int tg2_hud_active(void) {
    static int off = -1;
    if (off < 0) {
        const char *env = getenv("TG2_HUD_VECTOR");
        off = env && env[0] == '0';
    }
    return !off && tg2_highres_scale() > 1;
}
void tg2_hud_reset(void) {
    s_vram_valid = 0;
    s_notes = 0;
    memset(s_state, 0xFF, sizeof s_state);
    /* The surfaces are laid out in output pixels of one render scale. A piece
     * only clears its own area, so art of another scale must go here. */
    for (int s = 0; s < SURFACES; ++s) memset(s_surf[s].px, 0, sizeof s_surf[s].px);
}
void tg2_hud_prepare(const GVDP *v) {
    s_notes = 0;
    if (!tg2_hud_active()) return;
    layout_init();
    ++s_pictures;
    if (s_vram_valid && !memcmp(s_vram, v->vram, sizeof s_vram)) return;
    if (!s_vram_valid) memset(s_state, 0xFF, sizeof s_state);
    memcpy(s_vram, v->vram, sizeof s_vram);
    s_vram_valid = 1;
    s_native_pieces = 0;
    memset(s_owned, 0, sizeof s_owned);
    for (int s = 0; s < SURFACES; ++s) memset(s_surf[s].tile_ok, 1, sizeof s_surf[s].tile_ok);
    int id = 0;
    tach_piece(id++);
    for (int i = 0; i < 3; ++i) big_piece(id++, LEFT, 3 + i, 10);
    for (int i = 0; i < 3; ++i) small_piece(id++, LEFT, 3 + i, 24);
    nitro_piece(id++);
    for (int i = 0; i < 7; ++i) small_piece(id++, LEFT, i, 40);
    gear_piece(id++);
    car_piece(id++);
    map_piece(id++);
    for (int i = 0; i < 3; ++i) small_piece(id++, RIGHT, 1 + i, 53);
    small_piece(id++, RIGHT, 6, 53);
    big_piece(id++, RIGHT, 5, 50);
    big_piece(id++, RIGHT, 7, 50);
    for (int i = 0; i < 2; ++i) big_piece(id++, RIGHT, 2 + i, 66);
    for (int i = 0; i < 2; ++i) small_piece(id++, RIGHT, 4 + i, 66);
    marker_piece(id++, MARK_1P);
    marker_piece(id++, MARK_1ST);
    check_unowned();
}
int tg2_hud_vector_tile(unsigned attr) {
    unsigned t = attr & 2047;
    if ((attr & 0x7800) || t >= 0x116 || !s_vram_valid || s_tile_cell[t].surface < 0) return 0;
    return s_surf[s_tile_cell[t].surface].tile_ok[s_tile_cell[t].cy * (SURF_W / 8) + s_tile_cell[t].cx];
}
void tg2_hud_note(unsigned attr, int x, int y) {
    int t = (int)(attr & 2047);
    for (int i = s_notes - 1; i >= 0; --i)
        if (s_note[i].tile == t && s_note[i].x == x && s_note[i].y == y) return;
    if (s_notes < MAX_NOTES) s_note[s_notes++] = (Note){(short)t, (short)x, (short)y};
}
void tg2_hud_paint(const Tg2ActorCanvas *c) {
    int n = c->scale;
    s_drawn_tiles = 0;
    /* The two markers lie over the map, the player's over the leader's. */
    for (int layer = 0; layer < 3; ++layer)
        for (int i = 0; i < s_notes; ++i) {
            int s = s_tile_cell[s_note[i].tile].surface;
            if ((s == MARK_1P ? 2 : s == MARK_1ST ? 1 : 0) != layer) continue;
            int sx = s_tile_cell[s_note[i].tile].cx * 8 * n, sy = s_tile_cell[s_note[i].tile].cy * 8 * n;
            ++s_drawn_tiles;
            for (int row = 0; row < 8; ++row) {
                int line = s_note[i].y + row;
                if (line < 0 || line >= c->rows) continue;
                uint32_t pal[16];
                for (int k = 0; k < 16; ++k) pal[k] = genesis_dac_cram_to_argb(c->state[line].cram[k], 0);
                for (int j = 0; j < n; ++j) {
                    const Texel *t = &s_surf[s].px[sy + row * n + j][sx];
                    uint32_t *out = c->pixels + (size_t)(line * n + j) * c->stride;
                    for (int x = 0; x < 8 * n; ++x, ++t) {
                        int ox = s_note[i].x * n + x;
                        int clear = 255 - t->weight[0] - t->weight[1] - t->weight[2];
                        if (clear >= 255 || ox < 0 || ox >= c->width) continue;
                        if (t->weight[0] == 255 && clear == 0) { out[ox] = 0xFF000000u | pal[t->label[0] & 15]; continue; }
                        if (clear < 0) clear = 0;
                        int total = clear + t->weight[0] + t->weight[1] + t->weight[2];
                        uint32_t under = out[ox], colour = 0xFF000000u;
                        for (int shift = 0; shift <= 16; shift += 8) {
                            unsigned sum = ((under >> shift) & 255) * (unsigned)clear;
                            for (int k = 0; k < 3; ++k)
                                sum += ((pal[t->label[k] & 15] >> shift) & 255) * t->weight[k];
                            colour |= ((sum + (unsigned)total / 2) / (unsigned)total) << shift;
                        }
                        out[ox] = colour;
                    }
                }
            }
        }
}
int tg2_hud_json(char *out, int cap) {
    return snprintf(out, (size_t)cap, "\"hud_vector\":%d,\"hud_native_pieces\":%u,\"hud_vector_tiles\":%u,\"hud_pictures\":%u",
                    tg2_hud_active(), s_native_pieces, s_drawn_tiles, s_pictures);
}
