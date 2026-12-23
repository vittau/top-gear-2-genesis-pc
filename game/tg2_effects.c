/* tg2_effects.c — plane-A race effects at N x (docs/HIGHRES.md §16, task 46).
 *
 * Weather: the game scrolls one map of 1-2 pixel wide particles with a linear
 * horizontal shear ($8806..$8876). Each particle is drawn as one straight
 * streak at that shear instead of as a staircase of whole pixels.
 *
 * Tunnels: solid rectangles built from a depth scale ($BCFC..$CD70). The game
 * truncates their edges to pixels; the scale's fraction is put back, and at
 * 60 fps the edges move between the two real pictures.
 *
 * Presentation only: reads VDP snapshots and latched registers, writes host
 * pixels. */
#include "tg2_effects.h"
#include "tg2_actors.h"
#include "tg2_highres.h"
#include "tg2_memory.h"

#include "video/genesis_dac.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { ROWS = TG2_HIGHRES_ROWS, NATIVE_W = 256 };

int tg2_effects_active(void) {
    static int off = -1;
    if (off < 0) {
        const char *env = getenv("TG2_EFFECTS_VECTOR");
        off = env && env[0] == '0';
    }
    return !off && tg2_highres_scale() > 1;
}

/* Plane-A texel: palette index, or 0 when it is clear or low priority. */
static unsigned texel(const GVDP *v, int x, int y) {
    unsigned a = tg2_word(v->vram, ((v->reg[2] & 56u) << 10) + (unsigned)(((y >> 3) & 63) * 64 + ((x >> 3) & 63)) * 2);
    unsigned px = (unsigned)x & 7, py = (unsigned)y & 7;
    if (a & 0x800) px ^= 7;
    if (a & 0x1000) py ^= 7;
    unsigned b = v->vram[((a & 2047) * 32 + py * 4 + px / 2) & 65535], c = px & 1 ? b & 15 : b >> 4;
    return c && (a & 0x8000) ? ((a >> 9) & 48) | c : 0;
}
static int scroll_a(const GVDP *v, int line) {
    int mode = v->reg[11] & 3, y = mode == 0 ? 0 : mode == 2 ? line & ~7 : line;
    return (int)(tg2_word(v->vram, ((v->reg[13] & 63u) << 10) + (unsigned)y * 4) & 1023);
}

/* Rows as displayed: plane-A scroll, and what stays in front. */
static struct { int serial, ha, y, stripped; } s_row[ROWS];
static unsigned char s_front[ROWS][NATIVE_W];
static int s_serial;

/* ── Weather ─────────────────────────────────────────────────────────────── */

enum { MAP_X = 512, MAP_Y = 256, MAP_TOP = 128, MAX_PARTICLES = 4096 };
typedef struct { short x, y; unsigned char w, h, label; } Particle;
static Particle s_particle[MAX_PARTICLES];     /* sorted by y */
static short s_first[MAP_Y + 1];
static int s_particles, s_weather;
static unsigned char s_map[4096];               /* the name table it came from */
static int s_map_valid;

/* Split the weather map into its particles. Anything that is not a small
 * solid rectangle means this is some other art: keep it native. */
static void parse_weather(const GVDP *v) {
    static unsigned char texels[MAP_Y][MAP_X], seen[MAP_Y][MAP_X];
    s_particles = 0;
    memset(seen, 0, sizeof seen);
    for (int y = 0; y < MAP_Y; ++y)
        for (int x = 0; x < MAP_X; ++x) texels[y][x] = (unsigned char)texel(v, x, y + MAP_TOP);
    for (int y = 0; y < MAP_Y; ++y) {
        s_first[y] = (short)s_particles;
        for (int x = 0; x < MAP_X; ++x) {
            unsigned c = texels[y][x];
            if (!c || seen[y][x]) continue;
            /* A particle that wraps is found from its first row and column. */
            if ((!x && texels[y][MAP_X - 1] == c) || (!y && texels[MAP_Y - 1][x] == c)) continue;
            int w = 1, h = 1;
            while (w < 4 && texels[y][(x + w) % MAP_X] == c) ++w;
            while (h < 6 && texels[(y + h) % MAP_Y][x] == c) ++h;
            if (w > 3 || h > 5 || s_particles == MAX_PARTICLES) { s_particles = 0; return; }
            for (int r = 0; r < h; ++r)
                for (int k = 0; k < w; ++k) {
                    if (texels[(y + r) % MAP_Y][(x + k) % MAP_X] != c) { s_particles = 0; return; }
                    seen[(y + r) % MAP_Y][(x + k) % MAP_X] = 1;
                }
            s_particle[s_particles++] = (Particle){(short)x, (short)y, (unsigned char)w, (unsigned char)h, (unsigned char)c};
        }
    }
    s_first[MAP_Y] = (short)s_particles;
}

/* ── Sub-pixel painting ──────────────────────────────────────────────────── */

static uint32_t blend(uint32_t under, uint32_t over, double alpha) {
    uint32_t out = 0xFF000000u;
    for (int shift = 0; shift <= 16; shift += 8) {
        double a = (under >> shift) & 255, b = (over >> shift) & 255;
        out |= (uint32_t)(a + (b - a) * alpha + 0.5) << shift;
    }
    return out;
}
static int in_front(const Tg2ActorCanvas *c, int row, int x) {
    int nx = x / c->scale - c->origin;
    return nx >= 0 && nx < NATIVE_W && s_front[row][nx];
}
/* One streak: `x` is its centre at height `y0`; `slope` is dx per row. */
static void streak(const Tg2ActorCanvas *c, double x, double y0, double y1, double width,
                   double slope, int round, unsigned label) {
    int n = c->scale;
    double tilt = hypot(1, slope), half = width / 2;
    double reach = half * tilt + 1.0 / n;       /* ink and its soft edge */
    int py0 = (int)floor(y0 * n) - 1, py1 = (int)ceil(y1 * n) + 1;
    if (py0 < 0) py0 = 0;
    if (py1 > c->rows * n) py1 = c->rows * n;
    for (int py = py0; py < py1; ++py) {
        int row = py / n;
        double y = (py + 0.5) / n;
        double in = round ? fmax(y0 + half, fmin(y1 - half, y)) : y;
        double centre = x + slope * (in - y0), ends = fmax(y0 - y, y - y1);
        int px0 = (int)floor((centre - reach) * n), px1 = (int)ceil((centre + reach) * n);
        if (px0 < 0) px0 = 0;
        if (px1 > c->width) px1 = c->width;
        if (px0 >= px1) continue;
        uint32_t colour = genesis_dac_cram_to_argb(c->state[row].cram[label], 0);
        uint32_t *out = c->pixels + (size_t)py * c->stride;
        for (int px = px0; px < px1; ++px) {
            double dx = (px + 0.5) / n - centre;
            double d = round ? sqrt(dx * dx + (y - in) * (y - in)) - half : fmax(fabs(dx) / tilt - half, ends);
            double a = 0.5 - d * n;
            if (a <= 0 || in_front(c, row, px)) continue;
            out[px] = blend(out[px], colour, a > 1 ? 1 : a);
        }
    }
}

static void paint_weather(const Tg2ActorCanvas *c) {
    int snow = g_ram[0x2419] != 0;              /* descriptor bit 6 ($2B38) */
    for (int top = 0; top < c->rows;) {
        /* One band: consecutive rows of the map. */
        if (s_row[top].serial != s_serial || s_row[top].y < MAP_TOP || s_row[top].y >= MAP_TOP + MAP_Y) { ++top; continue; }
        int end = top + 1;
        while (end < c->rows && s_row[end].serial == s_serial && s_row[end].y == s_row[end - 1].y + 1 &&
               s_row[end].y < MAP_TOP + MAP_Y &&
               abs(((s_row[end].ha - s_row[end - 1].ha + 256) & 511) - 256) < 16) ++end;
        /* The shear is linear in the line number; fit it through the
         * band's whole-pixel scrolls. */
        double sum_l = 0, sum_x = 0, sum_ll = 0, sum_lx = 0, unwrapped = s_row[top].ha & 511;
        int count = end - top;
        for (int l = top; l < end; ++l) {
            if (l > top) unwrapped += ((s_row[l].ha - s_row[l - 1].ha + 256) & 511) - 256;
            sum_l += l; sum_x += unwrapped; sum_ll += (double)l * l; sum_lx += l * unwrapped;
        }
        double den = count * sum_ll - sum_l * sum_l;
        double slope = count > 8 && den > 0 ? (count * sum_lx - sum_l * sum_x) / den : 0;
        double base = (sum_x - slope * sum_l) / count;
        int first = s_row[top].y - MAP_TOP;
        for (int r = -5; r < count; ++r) {
            int my = (first + r) & (MAP_Y - 1);
            for (int i = s_first[my]; i < s_first[my + 1]; ++i) {
                const Particle *p = &s_particle[i];
                if (r + p->h <= 0) continue;
                double y0 = top + r, y1 = fmin(y0 + p->h, end);
                double x = c->origin + p->x + p->w / 2.0 + base + slope * y0;
                double width = snow ? p->w + 0.15 : p->w * 0.8;
                x = fmod(x + 8, MAP_X);
                if (x < 0) x += MAP_X;
                for (x -= 8; x < c->w1 + 8; x += MAP_X)
                    streak(c, x, fmax(y0, top), y1, width, slope, snow, p->label);
            }
        }
        top = end;
    }
}

/* ── Tunnels ─────────────────────────────────────────────────────────────── */

/* A band of rows with the same solid runs, in native coordinates. Outer
 * edges of the first and last run are the canvas edges. */
enum { MAX_RUNS = 6, MAX_BANDS = 12 };
#define FAR_EDGE 1e6
typedef struct {
    int runs, y0, y1;
    unsigned char label[MAX_RUNS];
    double edge[MAX_RUNS + 1], top, bottom;
} Band;
typedef struct { int count; Band band[MAX_BANDS]; } Bands;

static Bands s_bands;                           /* rows as displayed */
static Tg2Tunnel s_portals, s_other_portals;
static const GVDP *(*s_other_row)(int line);
static double s_amount;
static unsigned s_tunnel_pictures, s_refined, s_interpolated;

void tg2_tunnel_capture(Tg2Tunnel *t) {
    /* D1 = portal centre; $17E0 = this row's scale, $23CE/$23C8 = the scale
     * and centre kept for the far end. */
    struct { int centre; unsigned scale; } add[2] = {
        {(int16_t)g_cpu.D[1], tg2_ram16(0x17E0)}, {(int16_t)tg2_ram16(0x23C8), tg2_ram16(0x23CE)}};
    for (int i = 0; i < 2 && t->count < TG2_MAX_PORTALS; ++i) {
        t->portal[t->count].centre = (short)add[i].centre;
        t->portal[t->count++].scale = (unsigned short)add[i].scale;
    }
    if (t->count < TG2_MAX_PORTALS) {
        t->portal[t->count].centre = (short)add[0].centre;
        t->portal[t->count++].scale = (unsigned short)add[1].scale;
    }
}

static int tunnel_y(int y) { return y >= 88 && y < 128; }

/* The solid runs a tunnel row shows. 0: not a tunnel row. */
static int row_runs(const GVDP *v, int line, Band *b) {
    int y = (line + (v->vsram[0] & 1023)) & 511;
    if (!(v->reg[1] & 64) || !tunnel_y(y)) return 0;
    int ha = scroll_a(v, line), solid = 0;
    b->runs = 0;
    b->y0 = line;
    b->y1 = line + 1;
    for (int x = 0; x < NATIVE_W; ++x) {
        unsigned c = texel(v, x - ha, y);
        solid |= c != 0;
        if (b->runs && b->label[b->runs - 1] == c) continue;
        if (b->runs == MAX_RUNS) return 0;
        b->edge[b->runs] = x;
        b->label[b->runs++] = (unsigned char)c;
    }
    b->edge[0] = -FAR_EDGE;
    b->edge[b->runs] = FAR_EDGE;
    return solid;
}
static void add_row(Bands *all, const Band *row) {
    Band *last = all->count ? &all->band[all->count - 1] : NULL;
    if (last && last->y1 == row->y0 && last->runs == row->runs &&
        !memcmp(last->label, row->label, (size_t)row->runs) &&
        !memcmp(last->edge, row->edge, sizeof *row->edge * (size_t)(row->runs + 1))) {
        last->y1 = row->y1;
    } else if (all->count < MAX_BANDS) all->band[all->count++] = *row;
}

/* Give edges their dropped fraction back. An edge moves only when the
 * latched projection reproduces its displayed whole pixel. */
static void refine(Bands *all, const Tg2Tunnel *t) {
    for (int i = 0; i < all->count; ++i) {
        all->band[i].top = all->band[i].y0;
        all->band[i].bottom = all->band[i].y1;
    }
    for (int i = 0; i < all->count; ++i) {
        Band *b = &all->band[i];
        for (int e = 1; e < b->runs; ++e)
            for (unsigned k = 0; k < t->count; ++k) {
                int unit = t->portal[k].scale >> 4, found = 0;
                for (int wide = 0; wide < 2 && !found; ++wide) {
                    int half = wide ? unit + (unit >> 2) : unit;
                    double exact = t->portal[k].scale / 16.0 * (wide ? 1.25 : 1);
                    double centre = NATIVE_W / 2 + t->portal[k].centre;
                    if (b->edge[e] == centre - half) { b->edge[e] = centre - exact; found = 1; }
                    else if (b->edge[e] == centre + half) { b->edge[e] = centre + exact; found = 1; }
                }
                if (found) { ++s_refined; break; }
            }
        /* A portal wider than the native picture: its wall is still beyond
         * the native edge, where the wide picture shows it. */
        if (i && b->runs > 1 && b->runs + 2 <= MAX_RUNS && all->band[i - 1].runs == 1 &&
            b->label[0] == b->label[b->runs - 1] && b->label[0] && b->label[0] != all->band[i - 1].label[0])
            for (unsigned k = 0; k < t->count; ++k) {
                double exact = t->portal[k].scale / 16.0 * 1.25, centre = NATIVE_W / 2 + t->portal[k].centre;
                if (centre - exact > 0 || centre + exact < NATIVE_W) continue;
                memmove(b->label + 1, b->label, (size_t)b->runs);
                memmove(b->edge + 1, b->edge, sizeof *b->edge * (size_t)(b->runs + 1));
                b->label[0] = b->label[b->runs + 1] = all->band[i - 1].label[0];
                b->edge[0] = -FAR_EDGE;
                b->edge[1] = centre - exact;
                b->edge[b->runs + 1] = centre + exact;
                b->edge[b->runs + 2] = FAR_EDGE;
                b->runs += 2;
                break;
            }
    }
    /* Portal height: S/32 * 3/2 above the road ($BD7C..$BD8A). It moves the
     * boundary between the wall and the first framed band. */
    int first = -1, last = -1;
    for (int i = 0; i < all->count; ++i)
        if (all->band[i].runs > 1) { if (first < 0) first = i; last = i; }
    if (first > 0) {
        int height = all->band[last].y1 - all->band[first].y0;
        for (unsigned k = 0; k < t->count; ++k) {
            int half = t->portal[k].scale >> 5, whole = half + (half >> 1);
            double more = t->portal[k].scale * 3 / 64.0 - whole;
            if (abs(height - whole) > 1 || more < 0 || more >= 2) continue;
            all->band[first].top -= more;
            all->band[first - 1].bottom -= more;
            if (first == 1 && all->band[0].y0 > 8) {
                double wall = t->portal[k].scale * 9 / 256.0 - ((whole >> 1) + (whole >> 2));
                all->band[0].top -= fmax(0, fmin(2, wall));
            }
            ++s_refined;
            break;
        }
    }
}

static void interpolate(Bands *all) {
    if (!s_other_row || s_amount <= 0) return;
    Bands other = {0};
    for (int line = 0; line < ROWS; ++line) {
        Band row;
        const GVDP *v = s_other_row(line);
        if (v && row_runs(v, line, &row)) add_row(&other, &row);
    }
    refine(&other, &s_other_portals);
    if (other.count != all->count) return;
    for (int i = 0; i < all->count; ++i)
        if (other.band[i].runs != all->band[i].runs ||
            memcmp(other.band[i].label, all->band[i].label, (size_t)all->band[i].runs)) return;
    for (int i = 0; i < all->count; ++i) {
        Band *a = &all->band[i], *b = &other.band[i];
        a->top += (b->top - a->top) * s_amount;
        /* The foot stands on this picture's own road rows. */
        if (i + 1 < all->count && a[1].y0 == a->y1) a->bottom += (b->bottom - a->bottom) * s_amount;
        for (int e = 1; e < a->runs; ++e) a->edge[e] += (b->edge[e] - a->edge[e]) * s_amount;
    }
    ++s_interpolated;
}

static void paint_tunnel(const Tg2ActorCanvas *c) {
    static float weight[4096], sum[4096][3];
    int n = c->scale;
    refine(&s_bands, &s_portals);
    interpolate(&s_bands);
    ++s_tunnel_pictures;
    double top = s_bands.band[0].top, bottom = s_bands.band[s_bands.count - 1].bottom;
    for (int py = (int)floor(top * n); py < (int)ceil(bottom * n); ++py) {
        if (py < 0 || py >= c->rows * n) continue;
        int row = py / n;
        uint32_t *out = c->pixels + (size_t)py * c->stride;
        memset(weight, 0, sizeof *weight * (size_t)c->width);
        memset(sum, 0, sizeof *sum * (size_t)c->width);
        for (int i = 0; i < s_bands.count; ++i) {
            const Band *b = &s_bands.band[i];
            double rows = fmin(b->bottom * n, py + 1) - fmax(b->top * n, py);
            if (rows <= 0) continue;
            for (int r = 0; r < b->runs; ++r) {
                /* An opening raised by a fraction of a row shows there what its
                 * own first row does, not the scenery behind the wall. */
                const uint32_t *open = NULL;
                if (!b->label[r]) {
                    if (py >= b->y0 * n || b->y0 >= c->rows) continue;
                    open = c->pixels + (size_t)b->y0 * n * c->stride;
                }
                double x0 = fmax(0, (b->edge[r] + c->origin) * n), x1 = fmin(c->width, (b->edge[r + 1] + c->origin) * n);
                uint32_t colour = genesis_dac_cram_to_argb(c->state[row].cram[b->label[r]], 0);
                for (int px = (int)x0; px < x1; ++px) {
                    float a = (float)(rows * (fmin(x1, px + 1) - fmax(x0, px)));
                    weight[px] += a;
                    if (open) colour = open[px];
                    for (int ch = 0; ch < 3; ++ch) sum[px][ch] += a * ((colour >> (ch * 8)) & 255);
                }
            }
        }
        for (int px = 0; px < c->width; ++px) {
            if (weight[px] <= 0 || in_front(c, row, px)) continue;
            uint32_t colour = 0xFF000000u;
            float left = weight[px] < 1 ? 1 - weight[px] : 0;
            for (int ch = 0; ch < 3; ++ch) {
                float value = sum[px][ch] + left * ((out[px] >> (ch * 8)) & 255);
                colour |= (uint32_t)fminf(255, value + 0.5f) << (ch * 8);
            }
            out[px] = colour;
        }
    }
}

/* ── Interface ───────────────────────────────────────────────────────────── */

void tg2_effects_reset(void) {
    memset(s_row, 0, sizeof s_row);
    s_serial = s_weather = s_particles = s_map_valid = 0;
    s_bands.count = 0;
    s_portals.count = s_other_portals.count = 0;
    s_other_row = NULL;
}
void tg2_effects_prepare(const GVDP *v, const Tg2Tunnel *tunnel) {
    ++s_serial;
    s_bands.count = 0;
    s_other_row = NULL;
    s_weather = 0;
    s_portals.count = 0;
    if (!tg2_effects_active()) return;
    if (tunnel) s_portals = *tunnel;
    if (!g_ram[0x2418]) return;                 /* descriptor bit 5 ($2B24) */
    const unsigned char *map = &v->vram[(((v->reg[2] & 56u) << 10) + 16 * 128) & 0xFFFF];
    if (!s_map_valid || memcmp(s_map, map, sizeof s_map)) {
        parse_weather(v);
        memcpy(s_map, map, sizeof s_map);
        s_map_valid = 1;
    }
    s_weather = s_particles > 0;
}
int tg2_effects_weather(void) { return s_weather; }
int tg2_effects_tunnel_row(int line) {
    const Band *last = s_bands.count ? &s_bands.band[s_bands.count - 1] : NULL;
    return last && last->y1 == line + 1;
}
int tg2_effects_stripped(int line) {
    return line >= 0 && line < ROWS && s_row[line].serial == s_serial && s_row[line].stripped;
}
void tg2_effects_strip_row(const GVDP *v, int line, int nw, GVDPRasterRow *row,
                           const unsigned char *front, unsigned char *changed) {
    if (line < 0 || line >= ROWS || nw != NATIVE_W || !tg2_effects_active()) return;
    int offset = ((int)row->width - nw) / 2, tunnel = 0;
    int y = (line + (v->vsram[0] & 1023)) & 511;
    s_row[line].serial = s_serial;
    s_row[line].ha = scroll_a(v, line);
    s_row[line].y = y;
    s_row[line].stripped = 0;
    memcpy(s_front[line], front, NATIVE_W);
    if (s_portals.count) {
        Band b;
        if (row_runs(v, line, &b)) { add_row(&s_bands, &b); tunnel = 1; }
    }
    if (!tunnel && !(s_weather && y >= MAP_TOP && y < MAP_TOP + MAP_Y)) return;
    s_row[line].stripped = 1;
    for (int x = 0; x < nw; ++x)
        if ((row->plane_a[x + offset] & 0xC0) == 0xC0) { row->plane_a[x + offset] = 0; changed[x] = 1; }
}
void tg2_effects_blend(const GVDP *(*row)(int line), const Tg2Tunnel *tunnel, double amount) {
    s_other_row = row;
    s_amount = amount;
    if (tunnel) s_other_portals = *tunnel;
}
void tg2_effects_paint(const Tg2ActorCanvas *c) {
    if (!tg2_effects_active()) return;
    if (s_bands.count) paint_tunnel(c);
    if (s_weather) paint_weather(c);
}
int tg2_effects_json(char *out, int cap) {
    return snprintf(out, (size_t)cap, "\"weather_particles\":%d,\"tunnel_bands\":%d,\"tunnel_pictures\":%u,"
                    "\"tunnel_refined\":%u,\"tunnel_interpolated\":%u",
                    s_weather ? s_particles : 0, s_bands.count, s_tunnel_pictures, s_refined, s_interpolated);
}
