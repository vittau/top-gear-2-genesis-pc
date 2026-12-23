/* tg2_vector.c — flat polygons for the cars redrawn at N x (docs/HIGHRES.md §17). */
#include "tg2_vector.h"

#include <math.h>
#include <string.h>

/* Even-odd fill of the sample centres inside a polygon. */
void tg2_art_fill(Art *a, int colour, const double (*p)[2], int count) {
    int w = a->width * Q;
    for (int y = 0; y < a->height * Q; ++y) {
        double cross[MAX_POINTS], yc = (y + 0.5) / Q;
        int n = 0;
        for (int i = 0; i < count; ++i) {
            const double *s = p[i], *e = p[(i + 1) % count];
            if ((s[1] <= yc) == (e[1] <= yc)) continue;
            double x = s[0] + (e[0] - s[0]) * (yc - s[1]) / (e[1] - s[1]);
            int k = n++;
            while (k && cross[k - 1] > x) { cross[k] = cross[k - 1]; --k; }
            cross[k] = x;
        }
        for (int i = 0; i + 1 < n; i += 2) {
            int x0 = (int)ceil(cross[i] * Q - 0.5), x1 = (int)ceil(cross[i + 1] * Q - 0.5);
            if (x0 < 0) x0 = 0;
            if (x1 > w) x1 = w;
            if (x1 > x0) memset(a->samples + (size_t)y * w + x0, colour, (size_t)(x1 - x0));
        }
    }
}
void tg2_art_poly(Art *a, int colour, const float *v, int values) {
    double p[MAX_POINTS][2];
    int n = values / 2;
    if (n > MAX_POINTS) return;
    for (int i = 0; i < n; ++i) { p[i][0] = v[i * 2]; p[i][1] = v[i * 2 + 1]; }
    tg2_art_fill(a, colour, p, n);
}
/* Outline of a mitred line; returns the number of values. */
int tg2_art_stroke(float *out, double width, const float *v, int values) {
    int n = values / 2;
    if (n < 2 || n > MAX_POINTS / 2) return 0;
    for (int i = 0; i < n; ++i) {
        double nx[2], ny[2];
        for (int k = 0; k < 2; ++k) {
            int s = i - 1 + k;
            s = s < 0 ? 0 : s > n - 2 ? n - 2 : s;
            double dx = v[s * 2 + 2] - v[s * 2], dy = v[s * 2 + 3] - v[s * 2 + 1], len = hypot(dx, dy);
            nx[k] = -dy / len; ny[k] = dx / len;
        }
        double k = width / 2 / (1 + nx[0] * nx[1] + ny[0] * ny[1]);
        double ox = (nx[0] + nx[1]) * k, oy = (ny[0] + ny[1]) * k;
        float *l = out + i * 2, *r = out + (2 * n - 1 - i) * 2;
        l[0] = (float)(v[i * 2] + ox); l[1] = (float)(v[i * 2 + 1] + oy);
        r[0] = (float)(v[i * 2] - ox); r[1] = (float)(v[i * 2 + 1] - oy);
    }
    return n * 4;
}
void tg2_art_line(Art *a, int colour, double width, const float *v, int values) {
    float out[MAX_POINTS * 2];
    tg2_art_poly(a, colour, out, tg2_art_stroke(out, width, v, values));
}
void tg2_art_ellipse(Art *a, int colour, double x, double y, double rx, double ry) {
    double p[MAX_POINTS][2];
    for (int k = 0; k < MAX_POINTS; ++k) {
        double t = k * 6.283185307 / MAX_POINTS;
        p[k][0] = x + rx * cos(t); p[k][1] = y + ry * sin(t);
    }
    tg2_art_fill(a, colour, p, MAX_POINTS);
}
void tg2_art_arc(Art *a, int colour, double width, double x, double y, double rx, double ry, double from, double to) {
    enum { STEPS = 13 };
    float v[STEPS * 2];
    for (int k = 0; k < STEPS; ++k) {
        double t = (from + (to - from) * k / (STEPS - 1)) * 0.01745329252;
        v[k * 2] = (float)(x + rx * cos(t)); v[k * 2 + 1] = (float)(y + ry * sin(t));
    }
    tg2_art_line(a, colour, width, v, STEPS * 2);
}
void tg2_art_both(Art *a, int colour, const float *v, int values) {
    float m[MAX_POINTS * 2];
    if (values > MAX_POINTS * 2) return;
    for (int i = 0; i < values; ++i) m[i] = i & 1 ? v[i] : (float)a->width - v[i];
    tg2_art_poly(a, colour, v, values);
    tg2_art_poly(a, colour, m, values);
}
void tg2_art_both_line(Art *a, int colour, double width, const float *v, int values) {
    float out[MAX_POINTS * 2];
    tg2_art_both(a, colour, out, tg2_art_stroke(out, width, v, values));
}
