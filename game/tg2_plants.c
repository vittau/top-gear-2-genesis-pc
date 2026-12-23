/* tg2_plants.c — trees, bushes and rocks as vectors at N x (docs/HIGHRES.md §18).
 *
 * Their native art is dithered: single dots of two or three colours over
 * black. Each dot becomes one sharp leaf, or one irregular facet of a rock,
 * where the dot was, so the drawing keeps the original's shape, light and
 * colours at any size. Nothing here is copied art: the shapes are made from
 * the displayed sprite when it is first seen. */
#include "tg2_vector.h"

#include <math.h>

/* A fixed pseudo-random value in [0, 1) for a grid point. */
static double chance(int x, int y, int salt) {
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + (unsigned)salt * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return ((h ^ (h >> 16)) & 0xFFFF) / 65536.0;
}
static int texel(const Art *a, int x, int y) {
    return x < 0 || y < 0 || x >= a->width || y >= a->height ? 0 : a->texels[y * a->width + x];
}
/* A pointed leaf around (x, y), its tip in direction (dx, dy). */
static void leaf(Art *a, int colour, double x, double y, double dx, double dy, double length, double width) {
    double len = hypot(dx, dy);
    if (len < 1e-6) { dx = 0; dy = len = 1; }
    dx /= len; dy /= len;
    static const double at[8][2] = {{-0.5, 0}, {-0.25, 0.4}, {0.05, 0.5}, {0.3, 0.3}, {0.5, 0}, {0.3, -0.3}, {0.05, -0.5}, {-0.25, -0.4}};
    double p[8][2];
    for (int i = 0; i < 8; ++i) {
        double u = at[i][0] * length, v = at[i][1] * width;
        p[i][0] = x + dx * u - dy * v;
        p[i][1] = y + dy * u + dx * v;
    }
    tg2_art_fill(a, colour, (const double (*)[2])p, 8);
}
/* style 0: leaves hang outwards from the vertical axis (trees);
 * style 1: they fan out from the foot (bushes, hedges);
 * style 2: twigs round the centre (tumbleweed). */
void tg2_art_leaves(Art *a, double length, double width, int style, int rows) {
    double cx = a->width / 2.0, cy = style == 2 ? a->height / 2.0 : a->height * 1.1;
    static const int layer[] = {5, 14, 8, 9, 10, 13, 11, 0};
    for (int l = style == 2; layer[l]; ++l)
        for (int y = 0; y < rows; ++y) for (int x = 0; x < a->width; ++x) {
            int c = texel(a, x, y);
            if (l == 0 ? !c : c != layer[l]) continue;
            /* The same leaf, mirrored, on both halves of a symmetric tree. */
            int side = x + 0.5 < cx ? -1 : 1, mx = side < 0 ? x : a->width - 1 - x;
            double turn = (chance(mx, y, 1) - 0.5) * 1.3, px = x + 0.5, py = y + 0.5, dx, dy;
            if (style == 0) { dx = side * (0.35 + fabs(px - cx) / cx); dy = 0.75; }
            else { dx = px - cx; dy = (py - cy) * (style == 1 ? 1.4 : 1); }
            if (style == 2) { double t = dx; dx = -dy; dy = t; turn *= 1.6; }
            double cs = cos(turn), sn = sin(turn) * side, rx = dx * cs - dy * sn, ry = dx * sn + dy * cs;
            if (style == 2 && (x * y * 7 + x) % 3 == 0) { rx = px - cx; ry = py - cy; }
            leaf(a, l ? c : 5, px, py, rx, ry, length * (l ? 1 : 1.15), width * (l ? 1 : 1.5));
        }
}
/* Every dot of a rock is a facet; neighbours share their displaced corners. */
void tg2_art_stone(Art *a) {
    for (int y = 0; y < a->height; ++y) for (int x = 0; x < a->width; ++x) {
        int c = texel(a, x, y);
        if (!c) continue;
        double p[4][2];
        for (int i = 0; i < 4; ++i) {
            int gx = x + (i == 1 || i == 2), gy = y + (i >= 2);
            /* Pull the corner off a stair step: towards the odd cell out. */
            int q[4] = {texel(a, gx - 1, gy - 1), texel(a, gx, gy - 1), texel(a, gx, gy), texel(a, gx - 1, gy)};
            double mx = 0, my = 0;
            for (int k = 0; k < 4; ++k)
                if (q[(k + 1) & 3] == q[(k + 2) & 3] && q[(k + 2) & 3] == q[(k + 3) & 3] && q[k] != q[(k + 1) & 3]) {
                    mx = k == 1 || k == 2 ? 0.33 : -0.33; my = k >= 2 ? 0.33 : -0.33;
                }
            p[i][0] = gx + mx + (chance(gx, gy, 2) - 0.5) * 0.5;
            p[i][1] = gy + my + (chance(gx, gy, 3) - 0.5) * 0.5;
            if (gy >= a->height) p[i][1] = a->height;
            if (gy <= 0) p[i][1] = 0;
        }
        tg2_art_fill(a, c, (const double (*)[2])p, 4);
    }
}
