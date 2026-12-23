/* tg2_objects.c — signs, barrels, poles and plants as vectors at N x
 * (docs/HIGHRES.md §18).
 *
 * One drawing serves every version of an object (dark, light, snowy): it takes
 * its colours from the displayed sprite. Coordinates are native pixels. Colour
 * numbers are the game's own palette positions. */
#include "tg2_vector.h"

#include <math.h>
#include <string.h>

static int at(const Art *a, int x, int y) { return a->texels[y * a->width + x]; }
static void rect(Art *a, int colour, double x0, double y0, double x1, double y1) {
    const float v[] = {(float)x0, (float)y0, (float)x1, (float)y0, (float)x1, (float)y1, (float)x0, (float)y1};
    tg2_art_poly(a, colour, v, 8);
}
/* A rectangle with its corners cut by r. */
static void bevel(Art *a, int colour, double x0, double y0, double x1, double y1, double r) {
    const double p[8][2] = {{x0 + r, y0}, {x1 - r, y0}, {x1, y0 + r}, {x1, y1 - r}, {x1 - r, y1}, {x0 + r, y1}, {x0, y1 - r}, {x0, y0 + r}};
    tg2_art_fill(a, colour, p, 8);
}
/* A bank of snow hanging from (x0, y) to (x1, y) in rounded drips. */
static void snow(Art *a, double x0, double x1, double y, const float *drip, int drips) {
    double step = (x1 - x0) / drips;
    for (int layer = 0; layer < 2; ++layer)
        for (int i = 0; i < drips; ++i)
            tg2_art_ellipse(a, layer ? 12 : 10, x0 + (i + 0.5) * step, y, step * 0.62, drip[i] - (layer ? 0.8 : 0));
}

/* ---- Signs and markers ------------------------------------------------- */

/* The chevron board pointing right; the left one is its mirror image. */
static void draw_chevron(Art *a) {
    P(5, 0,3, 30,3, 30,22, 0,22);
    P(8, 1,4, 6.5f,4, 14.5f,12, 5.5f,21, 1,21);
    P(8, 25.5f,4, 29,4, 29,7.5f);
    P(8, 29,16.5f, 29,21, 24.5f,21);
    P(5, 20,0, 22.6f,3, 31,12, 22,22, 19.5f,24, 11,24, 11,20, 8.5f,21, 17.5f,12, 8.5f,3);
    P(5, 8.5f,3, 11.5f,3, 17.5f,12, 8,22, 5.5f,22, 14.5f,12, 6,3.5f);
    rect(a, 5, 11, 22, 19, 32);
    P(12, 5.5f,0, 19.5f,0, 31,11.6f, 31,12.4f, 19.5f,24, 5.5f,24, 17.5f,12);
    rect(a, 12, 14, 26, 16, 32);
    P(5, 2,32, 3.4f,31, 14,31, 14,32); P(5, 16,32, 16,31, 26.6f,31, 28,32);
    if (at(a, 2, 1) == 12) {                    /* snowed over */
        static const float drip[] = {3, 2.6f, 3.4f, 3.2f, 2.4f, 2.8f, 3.4f, 3.2f, 2.2f};
        snow(a, 0, 29.6, 1, drip, 9);
        P(12, 1,1.4f, 5,0, 21,0, 27.4f,1, 29,2.4f, 0.4f,2.4f);
        P(12, 7,1, 21,1, 23.4f,4, 9.4f,4);
    }
}
/* The pick-ups painted on the road: nitro, speed-up, money. */
static void draw_nitro(Art *a) {
    rect(a, 5, 0, 0, 28, 27);
    P(9, 3,2, 9.6f,2, 18,10.4f, 18,2, 25,2, 25,26, 18.4f,26, 18.4f,19.4f, 10,11, 10,26, 3,26);
}
static void draw_speed(Art *a) {
    rect(a, 5, 0, 0, 28, 27);
    P(8, 5,2, 25,2, 25,7, 9,7, 9,11, 23,11, 25,13, 25,24, 23,26, 3,26, 3,21, 19,21, 19,16, 5,16, 3,14, 3,4);
}
static void draw_money(Art *a) {
    rect(a, 5, 0, 0, 28, 27);
    P(11, 5,3, 25,3, 25,7, 8,7, 8,11, 23,11, 25,13, 25,23, 23,25, 3,25, 3,21, 20,21, 20,15, 5,15, 3,13, 3,5);
    rect(a, 5, 10.4, 1, 17.6, 3); rect(a, 5, 10.4, 25, 17.6, 27);
    rect(a, 11, 11, 1, 13, 27); rect(a, 11, 15, 1, 17, 27);
}
/* A gantry's lamp band. */
static void draw_band(Art *a) {
    P(11, 0,0, 112,0, 112,2.6f, 107.6f,7, 4.4f,7, 0,2.6f);
    P(12, 1.6f,2, 110.4f,2, 107.6f,5, 4.4f,5);
}

/* ---- Barriers, barrels, tyres ------------------------------------------ */

static void draw_barrier(Art *a) {
    int snowy = at(a, 1, 0) == 12;
    for (int k = 0; k < 2; ++k)                 /* posts */
        for (int side = 0; side < 2; ++side) {
            double x = side ? 32 : 8, y = k * 16 + 8, end = y + 8;
            bevel(a, 5, x, y - 2, x + 8, end, 1);
            bevel(a, 14, x + 1, y + 1.2, x + 7, end, 1.6);
            bevel(a, 13, x + 2, y + 1, x + 6, end, 1.2);
            bevel(a, 12, x + 3, y + 1, x + 5, end, 0.6);
            rect(a, 14, x + 1, end - 3, x + 2, end); rect(a, 14, x + 6, end - 3, x + 7, end);
            rect(a, 13, x + 2, end - 3, x + 3, end); rect(a, 13, x + 5, end - 3, x + 6, end);
            rect(a, 12, x + 3, end - 3, x + 5, end);
        }
    P(5, 2,32, 3,31, 9,31, 9,32); P(5, 15,32, 15,31, 33,31, 33,32); P(5, 39,32, 39,31, 45,31, 46,32);
    for (int k = 0; k < 2; ++k) {               /* boards */
        static const signed char orange[] = {0, 8, 16, 28, 36, 44};
        double y = k * 16;
        rect(a, 5, 0, y, 48, y + 8);
        rect(a, 14, 0, y, 48, y + 3);
        for (int i = 0; i < 6; ++i) {
            rect(a, 8, orange[i], y, orange[i] + 4, y + 8);
            rect(a, 9, orange[i], y, orange[i] + 4, y + 1);
            rect(a, 9, orange[i], y + 4.8, orange[i] + 4, y + 7);
        }
        rect(a, 12, 0, y + 1, 48, y + 2);
        if (snowy) {
            static const signed char at_x[] = {2, 7, 15, 24, 33, 41, 46}, wide[] = {3, 6, 5, 6, 5, 6, 3};
            static const float deep[] = {1.6f, 2.4f, 1.2f, 1.4f, 1.2f, 2.4f, 1.6f};
            rect(a, 12, 0, y, 48, y + 2);
            for (int i = 0; i < 7; ++i) tg2_art_ellipse(a, 12, at_x[i], y + 2, wide[i] * 0.72, deep[i]);
        }
    }
}
/* A steel drum: dark or light body, three hoops. */
static void draw_barrel(Art *a) {
    int body = at(a, 9, 12);
    bevel(a, 5, 2, 0, 30, 32, 1);
    rect(a, body, 3, 0.4, 29, 31.4);
    rect(a, 5, 5, 0, 7, 31); rect(a, 5, 25, 0, 27, 31);
    rect(a, 12, 15, 0, 17, 32);
    for (int k = 0; k < 4; ++k) {
        double y = k * 8;
        bevel(a, 5, 0, y - 0.9, 32, y + 3, 0.8);
        rect(a, body, 3, y - 1, 5, y); rect(a, body, 7, y - 1, 25, y); rect(a, body, 27, y - 1, 29, y);
        rect(a, 12, 15, y - 1, 17, y + 0.4);
        bevel(a, body, 0.2, y + 0.9, 31.8, y + 2.1, 0.5);
        rect(a, 12, 14, y + 0.9, 18, y + 2.1);
        rect(a, body, 15, y + 2.1, 17, y + 3);
    }
    P(5, 0,31, 32,31, 30,32, 2,32); rect(a, body, 9, 31, 23, 32);
    P(0, 0,3.4f, 2,3.4f, 2,6.6f, 0,6.6f); P(0, 30,3.4f, 32,3.4f, 32,6.6f, 30,6.6f);
    if (at(a, 2, 1) == 12) {
        static const float drip[] = {3, 2.6f, 3.2f, 2.8f, 2.4f, 2.6f, 3.2f, 3, 2.8f};
        snow(a, 0, 32, 1, drip, 9);
        P(12, 1,1.4f, 5,0, 23,0, 29.4f,1, 31.4f,2.4f, 0.4f,2.4f);
    }
}
/* A stack of tyres seen from the tread side. */
static void draw_tyres(Art *a) {
    rect(a, 5, 2, 0, 30, 32);
    for (int k = 0; k < 5; ++k) {               /* the light on each gap */
        double y = k * 8 - 1.6;
        bevel(a, 14, 9, y, 23, y + 3.2, 1); bevel(a, 13, 11.4, y, 20.6, y + 3.2, 1); bevel(a, 12, 14, y, 18, y + 3.2, 1);
    }
    for (int k = 0; k < 4; ++k) {
        double y = k * 8 + 0.9;
        bevel(a, 5, 0, y, 32, y + 6.2, 1.8);
        for (int i = 0; i < 8; ++i)             /* a herringbone tread */
            for (int half = 0; half < 2; ++half) {
                double x = 8.4 + i * 2, lean = half ? -1 : 1, y0 = y + (half ? 3.2 : 1.1), y1 = y0 + 1.9;
                int colour = i < 1 || i > 6 ? 14 : i == 3 || i == 4 ? 12 : i < 3 && !half ? 14 : i > 4 && !half ? 14 : 13;
                double s = half ? lean : 0, e = half ? 0 : lean;
                const float v[] = {(float)(x - s), (float)y0, (float)(x - s + 1.1), (float)y0, (float)(x - e + 1.1), (float)y1, (float)(x - e), (float)y1};
                tg2_art_poly(a, colour, v, 8);
            }
    }
}
/* The jump ramp. */
static void draw_ramp(Art *a) {
    P(5, 7,0, 93,0, 100,15, 0,15);
    P(13, 10,0, 90,0, 90,2, 10,2);
    P(13, 47,2, 53,2, 56.4f,15, 43.6f,15);
    rect(a, 12, 47, 0, 53, 1);
    for (int side = 0; side < 2; ++side)        /* hazard checks */
        for (int row = 0; row < 15; ++row)
            for (int col = row & 1 ? 0 : 1; col < 3; col += 2) {
                double x = 7 - row * 0.5 + col, x1 = x - 0.5;
                const double p[4][2] = {{side ? 100 - x : x, row}, {side ? 99 - x : x + 1, row}, {side ? 99 - x1 : x1 + 1, row + 1}, {side ? 100 - x1 : x1, row + 1}};
                tg2_art_fill(a, row & 1 ? 9 : 8, p, 4);
            }
}
static void draw_skid(Art *a) {
    P(5, 1,0.2f, 14,0, 14.6f,1.2f, 24,2, 25.4f,3, 30.6f,3.2f, 32,4.4f, 31.6f,6, 8,6, 5.4f,4.8f, 6.4f,3.2f, 8.4f,2.6f, 0.2f,1.9f);
}

/* ---- Poles ------------------------------------------------------------- */

/* Street lamp: its lamp to the right; the other one is the mirror image. */
static void draw_lamp(Art *a) {
    static const float path[] = {2.5f,33, 2.5f,5.4f, 3.1f,3.4f, 4.6f,1.7f, 7.4f,0.5f, 25,0.5f, 28.4f,1.5f, 31.5f,3.4f};
    int edge = at(a, 1, 20), neck = at(a, 1, 2) == 5 ? at(a, 3, 2) : edge, bulb = at(a, 20, 5), rim = at(a, 16, 7), grey = at(a, 5, 20);
    int wide = at(a, 3, 20);
    float inner[16];
    static const float follow[] = {5.5f,33, 5.5f,6.6f, 6.1f,4.9f, 7.4f,3.7f, 9.4f,3.5f, 31,3.5f};
    memcpy(inner, follow, sizeof follow);
    tg2_art_line(a, grey, 1, inner, 12);
    P(rim, 11.4f,3.6f, 31,3.6f, 31,5.4f, 29.8f,7, 27.8f,8, 16,8, 14,7.1f, 12.8f,5.6f);
    tg2_art_line(a, 5, 5, path, 16);
    tg2_art_line(a, neck, 3, path, 16);
    tg2_art_line(a, 12, 1, path, 16);
    P(5, 7.4f,2, 25,2, 28.6f,2.4f, 31,3.4f, 31,5, 17,5, 14.4f,6.3f, 13.6f,5.8f, 16.6f,3.8f, 27,3, 7.4f,3);
    P(rim, 9,3, 27,3, 16.6f,3.8f, 13.6f,5.4f, 11,3.8f, 9,3.8f);
    P(bulb, 17,5, 30.2f,5, 29.8f,6, 28.6f,7, 15.4f,7, 14.8f,6.3f);
    if (wide == 12 || edge != neck) {           /* snow lies on the post */
        rect(a, 5, 0, 6, 1, 32); rect(a, edge, 1, 6, 2, 32); rect(a, 12, 2, 6, 5, 32); rect(a, grey, 5, 6, 6, 32);
        P(12, 2,6, 2.4f,4.6f, 4,4, 5,5, 5,6);
    }
}
static void insulators(Art *a, double y) {
    for (int i = 0; i < 6; ++i) {
        double x = i < 3 ? 1 + i * 3 : 32 + (i - 3) * 3;
        bevel(a, 14, x - 0.1, y, x + 1.1, y + 6, 0.4);
        P(12, (float)x - 0.2f,(float)y + 1.3f, (float)x + 1,(float)y + 1, (float)x + 1.2f,(float)y + 2.8f, (float)x,(float)y + 3);
    }
}
/* Telegraph pole: three arms with insulators. */
static void draw_telegraph(Art *a) {
    int edge = at(a, 16, 8), body = at(a, 19, 8);
    bevel(a, 5, 16, 0, 24, 40, 1);
    rect(a, edge, 16, 1, 17, 32); rect(a, body, 17, 1, 23, 32);
    for (int k = 0; k < 3; ++k) {
        float y = (float)(k * 8);
        P(5, 0,y+2, 40,y+2, 40,y+6, 0,y+6);
        P(14, 0.6f,y+2.2f, 39.4f,y+2.2f, 39.4f,y+3, 0.6f,y+3);
        P(14, 0.6f,y+4, 39.4f,y+4, 39.4f,y+5, 0.6f,y+5);
        insulators(a, y + 1);
        P(5, 16,y+6, 24,y+6, 22,y+7, 18,y+7);
    }
}
/* ---- Egypt -------------------------------------------------------------- */

/* A papyrus with a rower, its roll on the left. */
static void draw_papyrus(Art *a) {
    P(5, 0,2, 2,1, 4,8, 2,23, 0,23, 1,20, 1,8);
    P(8, 1,2, 4,0.4f, 8,1, 8.6f,8, 8,15, 8.4f,20, 7,23, 1,23, 2.4f,19.6f, 1,16, 1,10, 2.4f,7.6f, 1,5);
    P(10, 8,1.2f, 10,0, 28,0.4f, 34,0.6f, 38,0, 44,1, 47,2, 47.4f,5, 46,8, 47.4f,11, 45.4f,13.4f, 47.4f,17, 46,20, 46.4f,22, 45,23, 8,23, 8,1.2f);
    LINE(11, 1.6f, 8.4f,1, 9.2f,5, 8.6f,9, 9.4f,13, 9.6f,16, 8.6f,20, 9.4f,23);
    LINE(11, 1.2f, 11,0.7f, 18,1.1f, 22,1.4f, 28,0.6f, 34,1, 38,0.6f, 43,1.7f, 46.4f,3);
    LINE(11, 1.2f, 46.6f,3, 46.8f,5.4f, 45.6f,8, 47,11, 45.2f,13.2f, 47,17, 45.6f,20, 46,22.6f);
    LINE(9, 1, 11.4f,1.4f, 12.4f,3, 14.4f,5, 13.4f,6.6f); LINE(9, 1, 10.4f,9.6f, 11.6f,12, 12.6f,14);
    LINE(9, 1, 8.4f,12.4f, 9.6f,14.6f, 8.6f,16.6f); LINE(9, 1, 42.4f,2.6f, 41.4f,4.4f, 40.4f,7.6f);
    LINE(9, 1, 45.4f,4.4f, 45.8f,6.4f); LINE(9, 1, 45,13, 43,15, 41.6f,18.4f);
    /* The rower. */
    P(9, 20,8, 22,6.4f, 25,6.4f, 27,8, 25.4f,9.6f, 28.4f,11.4f, 29,13.6f, 26.6f,14, 24.6f,11.8f, 24,13.4f, 20,13.4f);
    P(8, 20.4f,7.6f, 22.4f,6.4f, 25,7, 23.4f,9, 22,10.6f, 22.4f,13, 20,12.6f);
    P(8, 24.6f,8.8f, 27.8f,11.4f, 28,13.4f, 25.4f,11.6f);
    P(5, 23,4.8f, 24.4f,4, 26,4.2f, 25.6f,6.4f, 23.2f,7);
    P(8, 25.4f,5, 27,5, 26.4f,6.8f, 24.6f,7);
    P(8, 18.8f,13.4f, 20.6f,14, 18.6f,17.4f, 16.6f,20.4f, 15,20.4f);
    P(9, 20.2f,14.4f, 21,14.4f, 18.4f,19, 17.2f,19.6f);
    P(8, 23,14.4f, 25,14, 26.2f,17.6f, 27.8f,20.4f, 26,20.4f, 24.4f,17.6f);
    P(12, 20,13, 21,12, 23,12.2f, 23.6f,14, 23,15, 21,15.2f, 19.6f,14.2f);
    /* The boat and its oar. */
    P(9, 11,20, 39,20, 38,21, 12,21); P(9, 25,13, 38,13, 38,14, 25,14.2f);
    P(8, 36.4f,14, 38,14, 33,20.2f, 31,20.2f); P(9, 35.6f,14, 36.6f,14, 32.4f,19.4f, 31.6f,19.4f);
    P(8, 32,14, 33,14, 33,20, 32,20);
}
/* A carved stone column. */
static void draw_column(Art *a) {
    rect(a, 5, 2, 2, 14, 30); rect(a, 8, 3, 1, 13, 31); rect(a, 9, 4, 1, 12, 31);
    rect(a, 10, 5, 1, 11, 31); rect(a, 11, 6, 1, 10, 31); rect(a, 10, 7, 1, 9, 31);
    for (int k = 0; k < 3; ++k) {
        float y = (float)(k * 8 + 6);
        P(8, 3,y, 13,y, 13,y+1, 3,y+1); P(9, 6,y, 10,y, 10,y+1, 6,y+1);
        P(11, 5,y+4, 8,y+1.6f, 11,y+4, 8,y+6.6f); P(10, 6.4f,y+4, 8,y+2.8f, 9.6f,y+4, 8,y+5.4f);
        P(10, 3,y+3, 4.6f,y+4, 3,y+5); P(10, 13,y+3, 11.4f,y+4, 13,y+5);
    }
    for (int k = 0; k < 2; ++k) {               /* plinths */
        float y = k ? 29.6f : 0;
        P(8, 0,y, 16,y, 16,y+1.4f, 14,y+2.4f, 2,y+2.4f, 0,y+1.4f);
        P(10, 3,y, 13,y, 13,y+0.9f, 3,y+0.9f); P(11, 6,y, 10,y, 10,y+0.9f, 6,y+0.9f);
    }
}

/* ---- Plants and rocks --------------------------------------------------- */

static void trunk(Art *a, double cx, double top, double bark, double ground, double spread, double half) {
    double y = ground, h = a->height - y;
    tg2_art_ellipse(a, 5, cx, y + h / 2, spread, h * 0.42);
    const double p[8][2] = {{cx - half, top}, {cx + half, top}, {cx + half, y - 1}, {cx + half + 2, y + 1.6}, {cx + half + 1, y + 3}, {cx - half - 1, y + 3}, {cx - half - 2, y + 1.6}, {cx - half, y - 1}};
    tg2_art_fill(a, 5, p, 8);
    if (bark > 0) {
        const double b[5][2] = {{cx - 0.8, bark}, {cx + 0.8, bark}, {cx + 1.2, y + 3}, {cx, y + 3.6}, {cx - 1.2, y + 3}};
        tg2_art_fill(a, 9, b, 5);
    }
}
static void draw_poplar(Art *a) { trunk(a, 19, 78, 93, 98, 9.6, 2); tg2_art_leaves(a, 2.2, 1.1, 0, 82); }
static void draw_broadleaf(Art *a) { trunk(a, 24, 55, 64, 68.6, 6.8, 2); tg2_art_leaves(a, 2.2, 1.1, 0, 60); }
static void draw_snowy_pine(Art *a) { trunk(a, 20, 92, 0, 99.6, 8.6, 2); tg2_art_leaves(a, 2.3, 1, 0, 95); }
static void draw_bush(Art *a) {
    P(5, 3,24, 5,22, 43,22, 45,24); P(5, 13,20, 35,20, 33,23, 15,23);
    tg2_art_leaves(a, 2.2, 1.05, 1, 21);
}
static void draw_hedge(Art *a) { P(5, 1,14, 0,12, 2,9, 106,9, 108,12, 107,14); tg2_art_leaves(a, 2.1, 1.05, 1, 13); }
static void draw_tumbleweed(Art *a) { tg2_art_leaves(a, 2.8, 0.62, 2, 24); }
static void draw_hay(Art *a) {
    P(14, 5,0.4f, 20,0.4f, 21,9, 20,17, 21.6f,27.4f, 4,27.6f, 1,21, 0.6f,10);
    tg2_art_leaves(a, 2.3, 0.95, 1, 28);
    P(5, 4,28, 28.4f,28, 29,29, 4,29);
}
static void draw_rock(Art *a) { tg2_art_stone(a); }
/* Prickly pear: round pads, each with its rim and spines. */
static void pad(Art *a, int colour, double x, double y, double rx, double ry, double lean) {
    double p[32][2];
    for (int k = 0; k < 32; ++k) {
        double u = rx * cos(k * 0.19634954), v = ry * sin(k * 0.19634954);
        p[k][0] = x + u - v * lean; p[k][1] = y + v + u * lean;
    }
    tg2_art_fill(a, colour, (const double (*)[2])p, 32);
}
static void draw_cactus_bed(Art *a) {
    static const struct { float x, y, rx, ry, lean; int rim, flesh; } k_pad[] = {
        {4.2f, 5.6f, 2.9f, 5.4f, -0.45f, 8, 5}, {13.6f, 6.6f, 3, 4.2f, 0, 5, 10}, {20.6f, 5.4f, 2.4f, 5, 0.1f, 5, 10},
        {27.6f, 6, 2.7f, 5.8f, 0.22f, 8, 10}, {9.6f, 11.8f, 4.2f, 4.6f, -0.2f, 8, 5}, {21, 10.6f, 3.4f, 3.6f, 0, 5, 10},
        {25.6f, 13.6f, 5, 4.6f, 0, 8, 10}, {5.6f, 17.6f, 5, 2.1f, 0.06f, 8, 10}, {16.6f, 14.8f, 5.8f, 5.6f, 0, 8, 5}};
    P(5, 0,19.2f, 31,19.2f, 31,21, 0,21);
    for (int i = 0; i < 9; ++i) {
        double x = k_pad[i].x, y = k_pad[i].y, rx = k_pad[i].rx, ry = k_pad[i].ry, lean = k_pad[i].lean;
        pad(a, 5, x, y, rx + 0.4, ry + 0.4, lean);
        pad(a, k_pad[i].rim, x, y, rx, ry, lean);
        pad(a, k_pad[i].flesh, x, y, rx - 0.7, ry - 0.7, lean);
        for (int r = -3; r <= 3; ++r) for (int c = -3; c <= 3; ++c) {
            double sx = (c + (r & 1) * 0.5) * 2.5, sy = r * 1.7, ox = rx - 1.3, oy = ry - 1.2;
            if (sx * sx / (ox * ox) + sy * sy / (oy * oy) > 1) continue;
            pad(a, k_pad[i].flesh == 5 ? 10 : 5, x + sx - sy * lean, y + sy + sx * lean, 0.34, 0.6, 0.4);
        }
    }
    LINE(8, 0.6f, 7,20, 14,20.5f, 22,20);
}
/* Saguaro: a trunk and two arms, each ribbed. */
static void draw_saguaro(Art *a) {
    static const float trunk_line[] = {11,64, 11,4}, left[] = {3,12, 2.6f,25, 3.6f,30, 6.4f,33.6f, 10,36.4f};
    static const float right[] = {18.6f,5.4f, 18.6f,21, 17.8f,25, 15.4f,28.6f, 12.4f,31.4f};
    const struct { const float *line; int values; double width; } part[] = {{left, 10, 4.6}, {right, 10, 4.6}, {trunk_line, 4, 7}};
    tg2_art_ellipse(a, 5, 3, 11.6, 2.3, 2.6); tg2_art_ellipse(a, 5, 18.6, 5.4, 2.3, 2.4); tg2_art_ellipse(a, 5, 11.5, 4.4, 3.4, 4.4);
    for (int i = 0; i < 3; ++i) tg2_art_line(a, 5, part[i].width, part[i].line, part[i].values);
    for (int i = 0; i < 3; ++i) tg2_art_line(a, 8, i < 2 ? 2 : 3.6, part[i].line, part[i].values);
    tg2_art_ellipse(a, 8, 3, 12, 1, 1.2); tg2_art_ellipse(a, 8, 18.6, 5.4, 1, 1.2); tg2_art_ellipse(a, 8, 11.6, 3.4, 1.9, 2.8);
    LINE(5, 0.35f, 10.2f,3, 10,64); LINE(5, 0.35f, 12,3, 12,64);
    for (int y = 4; y < 62; y += 3) {           /* spines */
        float f = (float)y;
        LINE(8, 0.4f, 9.4f,f, 7.8f,f-0.9f); LINE(8, 0.4f, 13,f+1.5f, 14.6f,f+0.6f);
    }
    for (int y = 13; y < 30; y += 4) {
        float f = (float)y;
        LINE(5, 0.35f, 2,f, 3.4f,f+0.8f); LINE(5, 0.35f, 17.8f,f-6, 19.2f,f-5.2f);
    }
    P(5, 7,64, 8,62.4f, 19,62.4f, 21,64);
}

const Tg2KnownArt tg2_object_art[TG2_OBJECT_COUNT] = {
    {31, 32, 0xB6CA8096u, draw_chevron}, {31, 32, 0xDC6C8A11u, draw_chevron},
    {28, 27, 0x3080FC51u, draw_nitro}, {28, 27, 0x881FB401u, draw_speed}, {28, 27, 0x204C2F29u, draw_money},
    {112, 7, 0x9460549Bu, draw_band},
    {48, 32, 0xBED8CFD1u, draw_barrier}, {48, 32, 0xFE235155u, draw_barrier},
    {32, 32, 0x20C007ABu, draw_barrel}, {32, 32, 0x30208B14u, draw_barrel}, {32, 32, 0x46066483u, draw_barrel},
    {32, 32, 0x51012ED5u, draw_tyres}, {100, 15, 0x318002ADu, draw_ramp}, {32, 6, 0x1FB8233Bu, draw_skid},
    {31, 32, 0x6108A0E9u, draw_lamp}, {31, 32, 0x49E3615Au, draw_lamp}, {31, 32, 0xD89B979Fu, draw_lamp}, {31, 32, 0x83505BD7u, draw_lamp},
    {40, 32, 0x1F3A05EFu, draw_telegraph}, {40, 32, 0x8E86C81Eu, draw_telegraph},
    {48, 23, 0x2EFD502Bu, draw_papyrus}, {16, 32, 0x322650A5u, draw_column},
    {38, 107, 0x4775308Du, draw_poplar}, {48, 75, 0x5902D377u, draw_broadleaf}, {40, 104, 0xDBF3D62Bu, draw_snowy_pine},
    {48, 24, 0x6E505985u, draw_bush}, {108, 14, 0xAA73B8BFu, draw_hedge}, {31, 24, 0x7A9BC30Fu, draw_tumbleweed}, {29, 29, 0x177F71C6u, draw_hay},
    {32, 16, 0x21DE960Du, draw_rock}, {43, 43, 0x8C2CA73Eu, draw_rock}, {44, 29, 0xEE274888u, draw_rock}, {36, 21, 0xD05E5155u, draw_rock},
    {31, 21, 0x612FEBA8u, draw_cactus_bed}, {21, 64, 0xB1B17424u, draw_saguaro},
};
