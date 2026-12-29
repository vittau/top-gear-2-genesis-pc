/* tg2_cars.c — the cars redrawn as vectors at N x (docs/HIGHRES.md §17).
 *
 * Every car in a race, the player's included, uses the same three drawings
 * (straight, half turn, turn), mirrored for the other side; only the palette
 * line differs. They are redrawn here by hand as flat polygons in native pixel
 * units, bottom layer first, in the game's own colour indices. Smaller cars
 * are these drawings scaled down. */
#include "tg2_cars.h"
#include "tg2_hud.h"
#include "tg2_vector.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { HEIGHT = 31, STRAIGHT_W = 52 };
enum { LEFT_SIDE = 1, RIGHT_SIDE = 2, BOTH_SIDES = 3 };

static double place(const Art *a, double x) {
    const Map *m = a->map;
    if (!m) return x;
    while (m[2].from >= 0 && x > m[1].from) ++m;
    return m[0].to + (m[1].to - m[0].to) * (x - m[0].from) / (m[1].from - m[0].from);
}
/* A part of the straight car, on its left side, mirrored on the right, or both. */
static void part(Art *a, int side, int colour, const float *v, int values) {
    double p[MAX_POINTS][2];
    int n = values / 2;
    if (n > MAX_POINTS) return;
    for (int s = LEFT_SIDE; s <= RIGHT_SIDE; ++s) {
        if (!(side & s)) continue;
        for (int i = 0; i < n; ++i) {
            p[i][0] = place(a, s == LEFT_SIDE ? v[i * 2] : STRAIGHT_W - v[i * 2]);
            p[i][1] = v[i * 2 + 1];
        }
        tg2_art_fill(a, colour, p, n);
    }
}
static void part_line(Art *a, int side, int colour, double width, const float *v, int values) {
    float out[MAX_POINTS * 2];
    part(a, side, colour, out, tg2_art_stroke(out, width, v, values));
}
/* A round exhaust: a true circle on every drawing, with a black hole. */
static void ring(Art *a, int side, int colour, double x, double y, double radius, double hole) {
    for (int s = LEFT_SIDE; s <= RIGHT_SIDE; ++s) {
        if (!(side & s)) continue;
        double cx = place(a, s == LEFT_SIDE ? x : STRAIGHT_W - x), p[32][2];
        for (int layer = 0; layer < 2; ++layer) {
            for (int k = 0; k < 32; ++k) {
                p[k][0] = cx + (layer ? hole : radius) * cos(k * 0.19634954);
                p[k][1] = y + (layer ? hole : radius) * sin(k * 0.19634954);
            }
            tg2_art_fill(a, layer ? 5 : colour, (const double (*)[2])p, 32);
        }
    }
}
#define F(side, colour, ...) part(a, side, colour, VALUES(__VA_ARGS__))
#define FLINE(side, colour, width, ...) part_line(a, side, colour, width, VALUES(__VA_ARGS__))

/* Colours: 1 dark, 2 middle and 3 light bodywork, 5 black, 7 lamps, 12 number
 * plate, 14 grey. */

static void under(Art *a) {
    F(LEFT_SIDE, SHADOW, 9,29,43,29,43,31,9,31);
    F(BOTH_SIDES, 5, 1,25, 1,29.3f, 2.4f,31, 10.2f,31, 11.4f,29, 26,29, 26,24, 1,24);
    F(BOTH_SIDES, 14, 3.1f,28, 6,28, 9,29.2f, 8.6f,30, 4,30, 3,29.2f);
}
/* Lamps, plate, bumper: the same on all three drawings. */
static void rear(Art *a) {
    F(BOTH_SIDES, 2, 26,18, 26,25, 8.6f,25, 6.6f,23.6f, 5,21, 5,18);
    F(BOTH_SIDES, 5, 9,10, 26,10, 26,19, 7.6f,19, 6,17.4f, 6,13.4f, 7.2f,11);
    F(BOTH_SIDES, 1, 8.6f,11, 26,11, 26,12, 7.9f,12);
    F(BOTH_SIDES, 2, 17,12, 26,12, 26,13, 17,13);
    F(BOTH_SIDES, 1, 16,12, 17,12, 17,13, 16,13);
    F(BOTH_SIDES, 3, 16,13, 26,13, 26,18, 16,18);
    F(BOTH_SIDES, 12, 20,14, 26,14, 26,18, 20,18);
    F(BOTH_SIDES, 7, 8.4f,13, 15,13, 15,15, 7,15, 7,14.3f);
    F(BOTH_SIDES, 7, 7,16, 15,16, 15,18, 8.6f,18, 7,16.8f);
    F(BOTH_SIDES, 1, 6,21, 26,21, 26,24, 9,24, 7,23, 6,22);
}
static void underbody(Art *a) {
    F(BOTH_SIDES, 5, 8.4f,25, 26,25, 26,29, 8,29);
    F(BOTH_SIDES, 1, 14,25, 18,25, 18,26, 26,26, 26,27, 16,27);
    F(BOTH_SIDES, 2, 17,26, 18,26, 18,27, 17,27);
    ring(a, BOTH_SIDES, 14,12.5f,26.5f,1.45f,0.62f);
}
/* Lower fender: a light stripe curling under, dark on both sides. */
static void fender_foot(Art *a, int side) {
    F(side, 1, 0,23, 1,25.4f, 2.4f,26.6f, 3.6f,27.5f, 5.4f,28, 6.4f,29, 8.4f,29, 9.3f,28, 11,28, 11,27, 8,27, 7.8f,25.4f, 5,22);
    F(side, 2, 1,23, 2,25, 4,27, 7,27, 6,25.2f, 4.4f,23.4f, 4,22, 1,22);
}
static void fender(Art *a, int side) {
    F(side, 2, 5,9, 4,10, 4,11, 3,11.4f, 1.3f,13.3f, 0,16, 0,24, 9,25, 5.5f,19, 7,11);
    fender_foot(a, side);
    F(side, 1, 0,16, 1,16, 1,24, 0,24);
    FLINE(side, 1, 1, 3.9f,11.4f, 3.5f,13, 3.5f,21.5f, 4.7f,23.2f, 6.7f,24.8f, 7.5f,27);
    F(side, 1, 7,11, 8,11, 6,13.6f, 6,17.4f, 7.4f,19, 6,19, 5,17.4f, 5,13.6f);
    F(side, 3, 6,17.8f, 5,19, 5,21, 4,21, 4,18.6f, 5,17.4f);
    F(side, 3, 4,10, 5,10, 4.6f,11.4f, 2.4f,13.6f, 1,16, 0,16, 0,15.2f, 1.3f,12.9f, 3.2f,11);
}
static void crease(Art *a, int side) {
    FLINE(side, 1, 1, 3.5f,20, 3.5f,21.5f, 4.7f,23.2f, 6.7f,24.8f, 7.5f,27);
}
static void draw_straight(Art *a) {
    a->map = NULL;
    under(a);
    F(BOTH_SIDES, 5, 9.6f,3, 26,3, 26,7.4f, 8,7.4f, 8,6);
    F(BOTH_SIDES, 14, 12,3, 17,3, 15.2f,5, 10.8f,5);
    F(BOTH_SIDES, 14, 22,3, 26,3, 26,6, 24,6, 22,4.4f);
    F(BOTH_SIDES, 2, 4,4, 5,3, 6,3, 6,6, 8,7, 26,7, 26,11, 5,18, 4,18);
    F(BOTH_SIDES, 1, 11,3, 12,3, 10,6, 8.6f,6.8f, 7.4f,6.4f, 9.6f,4.4f);
    F(BOTH_SIDES, 2, 10,3, 11,3, 9,6, 8,6.6f, 7.6f,6);
    F(BOTH_SIDES, 3, 8.8f,3, 10,3, 8,6, 7,7, 7,5.6f);
    F(BOTH_SIDES, 2, 7,6.6f, 8,6, 11,6, 12,7, 10,8, 7,8);
    F(BOTH_SIDES, 1, 11,6, 15,6, 16.4f,7, 12,7);
    F(BOTH_SIDES, 2, 13,6, 14.4f,6, 15.6f,7, 13.6f,7);
    F(BOTH_SIDES, 1, 6,3, 7,3, 7,6, 6,6);
    fender(a, BOTH_SIDES);
    rear(a);
    F(BOTH_SIDES, 2, 5,6, 7,6, 7,9.6f, 5,12);
    F(BOTH_SIDES, 2, 7,8, 26,7, 26,10, 9,10, 7,12, 6,12);
    F(BOTH_SIDES, 1, 8,7, 10,7, 8,8.4f);
    F(BOTH_SIDES, 3, 10,7, 20,7, 21,8, 26,8, 26,9, 18,9, 17,8, 11,8, 8.6f,9.6f, 7,11.2f, 6,11, 7,9, 8,8.2f);
    F(BOTH_SIDES, 1, 12,9, 14,9, 14,10, 12,10);
    F(BOTH_SIDES, 2, 5,3.6f, 6.6f,2, 26,2, 26,3, 6,3, 6,6, 5,6);
    F(BOTH_SIDES, 3, 4,3.4f, 6.2f,1, 13.6f,1, 14.4f,0, 16,0, 16,1, 26,1, 26,2, 6.6f,2, 5,3.6f, 5,10.4f, 4,11);
    F(BOTH_SIDES, 2, 16,0, 26,0, 26,1, 16,1);
    F(BOTH_SIDES, 5, 16.4f,6, 26,6, 26,7, 17.4f,7);
    underbody(a);
    fender_foot(a, BOTH_SIDES);
    F(BOTH_SIDES, 1, 0,22, 1,22, 1,24, 0,24);
    crease(a, BOTH_SIDES);
}
static void draw_half_turn(Art *a) {
    static const Map up[] = {{0,6.4f},{5,11},{7,13},{15,22},{20,27},{32,39},{36,44},{45,53},{47,54.4f},{52,57}, {-1, 0}};
    static const Map low[] = {{0,6},{1,7},{3,11},{5,12.6f},{8,15},{14,21},{34,40},{38,44},{41,47},{50,56},{52,57}, {-1, 0}};
    a->map = up;
    a->map = low;
    under(a);
    a->map = up;
    P(SHADOW, 3.5f,25.5f,9,25.5f,9,27.8f,6,27.8f);
    P(5, 14,3,42,3,45,7,14,7);
    P(14, 14,3,16,3,14,4.6f);
    P(14, 21,3,30,3,30,4.4f,27.8f,6,23,6,21,4.4f);
    P(14, 36,3,41,3,43,5,37.6f,5);
    /* Side of the body. */
    P(2, 12,2.4f,10,3,9,5.2f,7,7.4f,4,9.4f,2,11.4f,1,13,0,15.4f,0,16,5,19,7,19,7,22,9,24,14,25,17,12,17,7,14,7,14,2.4f);
    P(2, 48,7.4f,54,7.4f,56,12,57,15,57,25,55,26,50,25,50,18);
    P(2, 13,6,21,6,22,7,14,8,13,8);
    P(5, 10.2f,5,11,5,11,6.8f,9.2f,8,8,8.3f,8,7.6f);
    P(1, 10,3.4f,11,4,10.2f,5.2f,8.8f,7.4f,7.8f,8.6f,7,9.6f,6.8f,9,8,7.4f,9.4f,5);
    P(1, 13,3,14,3,14,6,13,6);
    P(1, 13,7,15,7,14,8,11.4f,9,10.2f,9,11,8);
    P(1, 17,6,18,6,18.6f,7,17.6f,7);
    P(1, 21,6,22,6,22.8f,7,21.8f,7);
    LINE(1, 0.9f, 6.6f,11.6f, 6.4f,13, 6.4f,17.4f);
    /* Front wheel, the sill behind it, the rear arch. */
    P(1, 0,16,1,15,2,15,4,16.8f,6,18,7,18.4f,7,24,3,24,0,19);
    P(5, 1,15,2,15.4f,3,17.6f,3,21,4,22.6f,6,23,6,19,7,18.6f,7.6f,22,9,23.6f,10,25.4f,11.4f,27.4f,14,29,14,31,7.6f,31,6,29,6,26,3.2f,26,1,24.6f,0,22.4f,0,19,1,18);
    P(14, 1,19,2,19,2,23,1,23);
    P(14, 3,23,6,23,6,25,4.4f,25);
    rear(a);
    P(2, 12,7,52,7,53,11,51.6f,10,14,10,12.4f,12,11,17,11,10);
    P(3, 15,7,25,7,26,8,36,8,37,7,49,7,49,8,39,8,38,9,23,9,22,8,16,8,13.6f,9.4f,11.4f,11.4f,10.9f,13,10.9f,18,12,19,12,21,11,21,11,19.4f,9.9f,18.4f,9.9f,12.2f,12,9.2f);
    P(1, 18,9,21,9,21,10,18,10);
    P(1, 44,9,47,9,47,10,44,10);
    P(3, 49,8,51,8,51,9,54,9,54,10,52,10);
    P(1, 42,3,43,3,46.6f,7,44,7);
    P(2, 43,3,44.2f,3,48,7,45.8f,7);
    P(3, 44,3,45,3,49,7,47.8f,7);
    P(2, 53,3,54,3,54,11,51.6f,9.6f,49,8,49,7,53,7);
    P(1, 49,7,50,7,50,8,49,8);
    P(1, 52,3,53,3,53,6,52,6);
    P(2, 12,3,13.6f,2,53,2,54,3,13,3,13,7,11,7,11,3);
    P(3, 12,3,13.8f,1,14,0.6f,14.4f,0,16,0,16,1,37,1,37,0,38.6f,0,39.4f,1,52.6f,1,55,3.4f,55,10.6f,54,10,54,3.6f,52.8f,2,14,2,13,3);
    P(2, 16,0,37,0,37,1,16,1);
    P(5, 22.4f,6,41,6,40.4f,7,23.4f,7);
    /* Right fender. */
    P(5, 51,10,52.6f,10.6f,54,13,54,17.4f,52.4f,19,51,19);
    F(RIGHT_SIDE, 7, 8.4f,13, 15,13, 15,15, 7,15, 7,14.3f);
    F(RIGHT_SIDE, 7, 7,16, 15,16, 15,18, 8.6f,18, 7,16.8f);
    P(1, 53,10.8f,54,11,55,13.6f,55,17.4f,54,17.4f,54,13.6f);
    P(3, 54,10,55,10.6f,57,14.8f,57,16,56,16,55,12.8f);
    P(3, 55,16,56,16,56,18.6f,55,19);
    a->map = low;
    underbody(a);
    F(RIGHT_SIDE, 5, 8.4f,25, 11,25, 11,29, 7,29);
    ring(a, RIGHT_SIDE, 14,12.5f,26.5f,1.45f,0.62f);
    fender_foot(a, RIGHT_SIDE);
    crease(a, RIGHT_SIDE);
    a->map = up;
    P(1, 56,18,57,16,57,24,56,24.6f);
    /* Left foot: the stripe curls round the rear wheel. */
    P(1, 7,21.6f,8,23,9,25,10.2f,27,11,28,13.4f,28,14,29,16,29,18,28,18,27,16,27,15,25.2f,12,22.8f,10,21,14,21,16,24,12,24);
    P(1, 10,21,15,21,17,23.6f,12.4f,23.4f);
    P(2, 7,19,10,19,10,21.2f,12,23.4f,13.4f,25.2f,14,27,12,27,10,24.8f,8.2f,22.8f,7,21.4f);
    LINE(1, 1, 9.5f,19, 9.8f,21, 12.4f,23.4f, 14.2f,25.2f, 15,27.2f);
}
static void draw_turn(Art *a) {
    static const Map up[] = {{0,14},{1,14.8f},{3,19},{5,20.4f},{7,22},{12.5f,28},{15,30},{20,35},{32,48},{36,52},{45,61},{47,62.2f},{52,64}, {-1, 0}};
    static const Map low[] = {{0,14},{1,15},{2,16},{3,18.4f},{6,23},{9,24.4f},{12.5f,28},{14,30},{18,33},{34,49},{38,52.4f},{39.5f,53.6f},{42,55.4f},{45,58.2f},{46,59},{49,61},{51,63},{52,63.4f}, {-1, 0}};
    a->map = up;
    a->map = low;
    under(a);
    a->map = up;
    P(SHADOW, 6,25.6f,14,25.6f,14,28,10,28);
    P(2, 19,2,17,2.6f,14,4.8f,12,6.6f,9,8.6f,5,10.2f,3,13,1.6f,15,0.4f,17,5,17,10,19,16,20,18,22,22,24,24,25,26,12,26,2);
    P(2, 54,7.4f,62,7.4f,63.4f,11,64,14,64,23,62,26,56,25,56,18);
    P(5, 22,3,47,3,50,7,22,7);
    P(14, 24,3,34,3,32,6,27,6,24.6f,4.4f);
    P(14, 39,3,45,3,47,5,41,5);
    P(5, 17.4f,3,18,3,18,6,16.4f,8,14.4f,9,13.8f,8.2f,15.4f,5.8f);
    P(1, 16.4f,3,17.5f,3.2f,15.6f,6,14,8.4f,12,8.9f,11,8.2f,13.4f,6);
    P(1, 18,5,18.4f,7,16.4f,8.8f,15,9.2f,16.6f,7.4f);
    P(1, 22,6,24,6,24.8f,7,22,7);
    P(2, 24,6,27,6,28,7,24.8f,7);
    LINE(1, 0.9f, 10.5f,11, 9.5f,13, 9.5f,18);
    LINE(1, 0.9f, 15.5f,9, 14.5f,11, 14.4f,14, 13.5f,16, 13.5f,18);
    P(5, 12,14,13,14,13,15,12,15);
    P(3, 14,17,16,17,16,18,14,18);
    /* Front wheel and sill, rear wheel. */
    P(1, 0,16.4f,1.6f,15,3,15,5,16,7,17,9.6f,18,12,18.8f,13,19.6f,13,24,11,24,6,24,1,20,0,19.4f);
    P(5, 2,16.4f,3,15,4,15.2f,5,16.6f,5,20.8f,7,23,11,23.4f,13,24,14,26,4.4f,26,2.2f,23.8f,1,20.8f,1,19,2,18.6f);
    P(14, 3,19,4,19,4,23,3,23);
    P(14, 6,23,11,23,11,25,7.4f,25);
    P(5, 12.4f,19,14,17.6f,15,18,16,19.6f,16.4f,21.8f,18,24,20,27,23,29,26,29,25.4f,31,15.6f,31,13.8f,28.6f,13,26,12,24,12,20.6f);
    P(14, 15,21,16,21,15,23.6f,15,28,16,29,15,29,14,27.6f,14,23);
    P(14, 18,28,22.8f,28,24,29.4f,23.6f,30,19.4f,30,18,29);
    rear(a);
    P(2, 18,6,21,6,21,7,58,7,61,11,59,10,23,10,21,12.4f,20.6f,20,17,20,18,11);
    P(3, 21,7,32,7,33,8,44,8,45,7,55,7,55,8,47,8,46,9,31,9,30,8,24,8,21.6f,10.4f,19.4f,11.6f,18.9f,13,18.9f,18,20,19,20,21,19,21,19,19.4f,17.9f,18.4f,17.9f,12,20,10.4f,21,9);
    LINE(1, 1, 20.5f,13.8f, 20.5f,17.2f);
    P(1, 26,9,28,9,28,10,26,10);
    P(1, 52,9,54,9,54,10,52,10);
    P(1, 56,7,57,7,57,8,56,8);
    P(3, 55,8,58,8,58,9,62,9.6f,62,11,60.6f,10.6f,58.6f,9.8f);
    P(1, 47,3,48,3,51.4f,7,49,7);
    P(2, 48,3,49,3,53,7,50.8f,7);
    P(3, 48.8f,3,50,3,54,7,52.8f,7);
    P(2, 59,3,61,3,61,10,59,9);
    P(2, 18,3,18,2,22,1,22,2,21,3,21,7,18,7);
    P(3, 21,3,22,3,22,8,21,9);
    P(2, 21.6f,3,22.4f,2,59.4f,2,60.6f,3);
    P(3, 22,1,59.6f,1,62,3.4f,62,10.4f,61,10,61,3.6f,59.4f,2,21,2);
    P(3, 18.8f,1,19.4f,0,21,0,21,1);
    P(2, 18,2,18.4f,1,22,1,22,2);
    P(3, 38,0,39.6f,0,40.4f,1,38,1);
    P(2, 21,0,38,0,38,1,21,1);
    P(5, 27.4f,6,47,6,46.4f,7,28.4f,7);
    /* Right fender. */
    P(5, 59,10,60.6f,10.6f,62,13,62,17.4f,60.4f,19,59,19);
    F(RIGHT_SIDE, 7, 8.4f,13, 15,13, 15,15, 7,15, 7,14.3f);
    F(RIGHT_SIDE, 7, 7,16, 15,16, 15,18, 8.6f,18, 7,16.8f);
    P(1, 61,10.8f,62,11,63,13.6f,63,17.4f,62,17.4f,62,13.4f);
    P(3, 61.4f,10,63,10.4f,64,12.6f,64,18.6f,63,19,63,21,62,21,62,18.6f,63,17.4f,63,13,62,11);
    a->map = low;
    underbody(a);
    P(5, 53,25,57.4f,25,57,27,54,29,52,29,52,25);
    ring(a, RIGHT_SIDE, 14,12.5f,26.5f,1.45f,0.62f);
    a->map = up;
    P(1, 63,20.6f,64,20.6f,64,23.4f,63,25.4f,61.6f,27,59,28,58,29,56,29,55.2f,28,53.6f,28,54.6f,27,57,27,57.4f,25,59.4f,22.6f,61,20.6f);
    P(2, 62,20.6f,63,20.6f,63,22.8f,61.4f,25,60,27,58.4f,27,59.4f,24.8f,61.2f,22.6f);
    P(2, 60,21,61,21,60.6f,22.6f,58.4f,24.6f,57,25,55,25,55,24,58,23.4f,60,22.4f);
    LINE(1, 0.8f, 61.5f,20.8f, 61.2f,22.4f, 59,24.8f, 58,27);
    P(14, 57.8f,28,61.6f,28,62,29,61,30,57,30,56,29.2f);
    /* Left foot. */
    P(1, 16,20,16.4f,22,18,24.2f,20,27,22,28,24,29,26,29,27,28,27,27,25,27,24,25,21,22,21,21,25,21,25,24,20,24);
    P(1, 21,21,25,21,26,23.8f,23,23.2f,21,22.2f);
    P(2, 16,19,19,19,19,21.4f,21,23.2f,23,25,24,27,22,27,20.4f,25,18.2f,23,17,21.2f);
    P(2, 20,20,21,20,21,22,23,23,26,24,26,25,24,25,21.6f,23.2f,20,22);
    LINE(1, 1, 18.5f,19, 19.4f,21.8f, 22.4f,24.4f, 24.6f,27.2f);
}

/* The native drawings these replace: size and FNV-1a of their colours. */
enum { DRIVE_COUNT = 3 };
static const Tg2KnownArt k_drive[DRIVE_COUNT] = {
    {64, HEIGHT, 0x72976D67u, draw_turn},
    {57, HEIGHT, 0x942D6739u, draw_half_turn},
    {52, HEIGHT, 0x9020703Fu, draw_straight},
};

unsigned tg2_art_hash(const unsigned char *t, int w, int h) {
    unsigned hash = 2166136261u;
    for (int i = 0; i < w * h; ++i) hash = (hash ^ (t[i] & 15u)) * 16777619u;
    return hash;
}
static unsigned hash_texels(const unsigned char *t, int w, int h, int mirror) {
    unsigned hash = 2166136261u;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) hash = (hash ^ (t[y * w + (mirror ? w - 1 - x : x)] & 15u)) * 16777619u;
    return hash;
}
/* The drawing a texture is, or NULL; `art` keeps the finished drawings. */
static const Tg2CarArt *known_art(const Tg2KnownArt *known, Tg2CarArt *art, int count,
                                  const unsigned char *texels, int w, int h, int *mirror) {
    for (int i = 0; i < count; ++i) {
        if (w != known[i].width || h != known[i].height) continue;
        if (hash_texels(texels, w, h, 0) == known[i].hash) *mirror = 0;
        else if (hash_texels(texels, w, h, 1) == known[i].hash) *mirror = 1;
        else continue;
        if (!art[i].samples) {
            Art a = {calloc((size_t)w * Q, (size_t)h * Q), w, h, NULL, NULL};
            unsigned char *plain = malloc((size_t)w * (size_t)h);
            if (!a.samples || !plain) { free(a.samples); free(plain); return NULL; }
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) plain[y * w + x] = texels[y * w + (*mirror ? w - 1 - x : x)] & 15u;
            a.texels = plain;
            known[i].draw(&a);
            free(plain);
            art[i] = (Tg2CarArt){w, h, a.samples};
        }
        return &art[i];
    }
    return NULL;
}
const Tg2CarArt *tg2_car_vector(const unsigned char *texels, int w, int h, int *mirror) {
    static Tg2CarArt drive[DRIVE_COUNT], spin[TG2_SPIN_COUNT], roll[TG2_ROLL_COUNT], jump[TG2_JUMP_COUNT];
    static int off = -1;
    if (off < 0) {
        const char *env = getenv("TG2_CAR_VECTOR");
        off = env && env[0] == '0';
    }
    if (off) return NULL;
    const Tg2CarArt *found = known_art(k_drive, drive, DRIVE_COUNT, texels, w, h, mirror);
    if (!found) found = known_art(tg2_spin_art, spin, TG2_SPIN_COUNT, texels, w, h, mirror);
    if (!found) found = known_art(tg2_roll_art, roll, TG2_ROLL_COUNT, texels, w, h, mirror);
    return found ? found : known_art(tg2_jump_art, jump, TG2_JUMP_COUNT, texels, w, h, mirror);
}

/* The nitro flame at an exhaust: three sizes the game cycles through, drawn for
 * the left exhaust (the right one is mirrored). Outline first, then the fire. */
enum { FLAME_OUTLINE = 12, FLAME_FIRE = 11 };
static const struct { int width, height; unsigned hash; float outline[40], fire[40]; int outlines, fires; } k_flame[3] = {
    {5, 6, 0x95CD31D9u,
       {
        2.5,0, 3.2,1.2, 4.3,1.8, 5,3, 5,4, 4.3,5.1, 3.2,6, 1.8,6, 0.7,5.1, 0,4.1, 0,2.9,
        0.7,1.8, 1.8,1.2,
       }, {
        2.5,1, 3,2, 3.8,2.5, 4.1,3.5, 3.8,4.5, 3,5.1, 2.5,5.8, 2,5.1, 1.2,4.4, 0.1,3.5, 1.2,2.6,
        2,2,
       }, 26, 24},
    {7, 6, 0x7E444DF4u,
       {
        3.6,0, 4.4,1.1, 5.5,1.6, 6.4,2.4, 7,3.4, 7,4.5, 6.2,5.5, 5.2,6, 2.3,6, 1.1,5.3, 0,4.5,
        0,2.7, 0.5,1.8, 1.4,1.1, 2.8,1,
       }, {
        3.6,1, 4,1.9, 5,2.3, 5.7,3, 6.1,3.8, 5.8,4.6, 5,5.1, 2.7,5.1, 1.7,4.4, 0.1,3.5, 1.1,2.8,
        1.5,2, 2.9,1.9,
       }, 30, 26},
    {8, 7, 0xE1E55738u,
       {
        1.7,0, 2.6,0, 3.4,0.9, 5.1,1, 6.4,0, 7.2,0.9, 7.7,2, 8,2.8, 8,4.4, 7.4,5.3, 6.8,6.2,
        5.8,7, 2.2,7, 1.2,6.2, 0.6,5.3, 0,4.4, 0,2.8, 0.3,1.6, 0.9,0.8,
       }, {
        2,0.9, 2.8,1.4, 3.4,2, 4.9,2, 6.3,1, 6.8,2.1, 7,2.9, 7.9,3.5, 7,4.1, 6.6,5, 5.6,6,
        2.4,6, 1.4,5, 1,4.1, 0.1,3.5, 1,2.9, 1.2,2,
       }, 38, 34},
};
const Tg2CarArt *tg2_flame_vector(const unsigned char *texels, int w, int h, int *mirror) {
    static Tg2CarArt art[3];
    for (int i = 0; i < 3; ++i) {
        if (w != k_flame[i].width || h != k_flame[i].height) continue;
        if (hash_texels(texels, w, h, 0) == k_flame[i].hash) *mirror = 0;
        else if (hash_texels(texels, w, h, 1) == k_flame[i].hash) *mirror = 1;
        else return NULL;
        if (!art[i].samples) {
            Art a = {calloc((size_t)w * Q, (size_t)h * Q), w, h, NULL, NULL};
            if (!a.samples) return NULL;
            tg2_art_poly(&a, FLAME_OUTLINE, k_flame[i].outline, k_flame[i].outlines);
            tg2_art_poly(&a, FLAME_FIRE, k_flame[i].fire, k_flame[i].fires);
            art[i] = (Tg2CarArt){w, h, a.samples};
        }
        return &art[i];
    }
    return NULL;
}

/* Smoke from a wheel: three puffs of round billows, grey at the edge. */
static const struct { unsigned hash; int count; float at[9][3]; } k_smoke[3] = {
    {0xAFD86E55u, 6, {{5.6f,14.1f,1.7f}, {7.4f,13.7f,2.1f}, {9.6f,14,1.9f}, {11.5f,14.6f,1.5f}, {13.2f,15.1f,1}, {14.6f,15.4f,0.7f}}},
    {0xEDA728D3u, 6, {{6,12.3f,2.3f}, {8.2f,11.5f,2.6f}, {10.5f,12.8f,2.2f}, {12.3f,13.9f,1.8f}, {13.9f,14.8f,1.3f}, {15.1f,15.3f,0.8f}}},
    {0x14E8EE7Du, 9, {{5.6f,8,2.8f}, {4.8f,10,2.7f}, {12.4f,9,2.8f}, {13.4f,10,2.4f}, {9,9.4f,3.2f}, {6.2f,12,2},
                      {9.4f,13,2.9f}, {12.4f,14.2f,2}, {14.4f,14.9f,1.3f}}},
};
const Tg2CarArt *tg2_dust_vector(const unsigned char *texels) {
    enum { N = TG2_DUST_SIZE, KEPT = 12, GREY = 14, WHITE = 12, SPARK = 11, BLACK = 5 };
    static struct { unsigned hash; Tg2CarArt art; } kept[KEPT];
    static int count;
    unsigned hash = hash_texels(texels, N, N, 0), colours = 0;
    for (int i = 0; i < count; ++i) if (kept[i].hash == hash) return &kept[i].art;
    for (int i = 0; i < N * N; ++i) if (texels[i]) colours |= 1u << texels[i];
    int smoke = -1;
    for (int i = 0; i < 3; ++i) if (k_smoke[i].hash == hash) smoke = i;
    int specks = colours == 1u << BLACK || colours == 1u << WHITE || colours == 1u << SPARK;
    if ((smoke < 0 && !specks) || count == KEPT) return NULL;
    Art a = {calloc((size_t)N * Q, (size_t)N * Q), N, N, NULL, NULL};
    if (!a.samples) return NULL;
    for (int layer = 0; layer < 2 && smoke >= 0; ++layer)
        for (int i = 0; i < k_smoke[smoke].count; ++i) {
            const float *c = k_smoke[smoke].at[i];
            double r = c[2] - (layer ? 0.55 : 0);
            tg2_art_ellipse(&a, layer ? WHITE : GREY, c[0] + (layer ? 0.15 : 0), c[1] - (layer ? 0.2 : 0), r, r);
        }
    if (smoke == 2) {
        tg2_art_arc(&a, GREY, 0.5, 6.2, 8.4, 1.7, 1.7, 10, 120);
        tg2_art_arc(&a, GREY, 0.5, 11.6, 9.4, 1.8, 1.8, 60, 170);
        tg2_art_arc(&a, GREY, 0.5, 8.6, 12.4, 1.8, 1.8, 20, 120);
    }
    for (int i = 0; i < N * N && smoke < 0; ++i) {
        double x = i % N + 0.5, y = i / N + 0.5, r = 0.48 + 0.08 * ((i % N * 5 + i / N * 3) % 3);
        if (!texels[i]) continue;
        if (texels[i] == SPARK) {
            const float star[] = {(float)x,(float)y-0.9f, (float)x+0.25f,(float)y-0.25f, (float)x+0.9f,(float)y,
                (float)x+0.25f,(float)y+0.25f, (float)x,(float)y+0.9f, (float)x-0.25f,(float)y+0.25f,
                (float)x-0.9f,(float)y, (float)x-0.25f,(float)y-0.25f};
            tg2_art_poly(&a, SPARK, star, 16);
        } else tg2_art_ellipse(&a, texels[i], x, y, r, r);
    }
    kept[count].hash = hash;
    kept[count].art = (Tg2CarArt){N, N, a.samples};
    return &kept[count++].art;
}

const Tg2CarArt *tg2_air_shadow_vector(const unsigned char *texels, int w, int h) {
    enum { KEPT = 14, MOST_ROWS = 16 };
    static struct { unsigned hash; Tg2CarArt art; } kept[KEPT];
    static int count;
    unsigned hash = hash_texels(texels, w, h, 0);
    for (int i = 0; i < count; ++i)
        if (kept[i].hash == hash && kept[i].art.width == w && kept[i].art.height == h) return &kept[i].art;
    int left[MOST_ROWS], right[MOST_ROWS], top = -1, rows = 0;
    if (h > MOST_ROWS || count == KEPT) return NULL;
    for (int y = 0; y < h; ++y) {
        int l = -1, r = -1;
        for (int x = 0; x < w; ++x) {
            unsigned t = texels[y * w + x];
            if (!t) continue;
            if (t != 5 || (x && texels[y * w + x - 1])) return NULL;
            if (l < 0) l = x;
            r = x + 1;
        }
        if (l < 0) continue;
        if (top < 0) top = y;
        if (y != top + rows) return NULL;      /* one shape, no empty row in it */
        left[rows] = l; right[rows++] = r;
    }
    if (rows < 3) return NULL;
    /* Outline: down the right ends, back up the left ends, a point a row and
     * one more on the top and the bottom edge. An end that only steps in
     * between its neighbours is the checker, not the shape. */
    float v[(MOST_ROWS + 2) * 4];
    for (int at = 0; at < rows + 2; ++at) {
        int y = at == 0 ? 0 : at > rows ? rows - 1 : at - 1, l = left[y], r = right[y];
        if (y > 0 && y < rows - 1) {
            int l2 = left[y - 1] > left[y + 1] ? left[y - 1] : left[y + 1];
            int r2 = right[y - 1] < right[y + 1] ? right[y - 1] : right[y + 1];
            if (l > l2) l = l2;
            if (r < r2) r = r2;
        }
        int back = 2 * (rows + 2) - 1 - at;
        v[at * 2] = (float)r; v[back * 2] = (float)l;
        v[at * 2 + 1] = v[back * 2 + 1] = (float)top + (at == 0 ? 0 : at > rows ? (float)rows : (float)y + 0.5f);
    }
    Art a = {calloc((size_t)w * Q, (size_t)h * Q), w, h, NULL, NULL};
    if (!a.samples) return NULL;
    tg2_art_poly(&a, SHADOW, v, (rows + 2) * 4);
    kept[count].hash = hash;
    kept[count].art = (Tg2CarArt){w, h, a.samples};
    return &kept[count++].art;
}
static int objects_on(void) {
    static int off = -1;
    if (off < 0) {
        const char *env = getenv("TG2_OBJECT_VECTOR");
        off = env && env[0] == '0';
    }
    return !off;
}
const Tg2CarArt *tg2_object_vector(const unsigned char *texels, int w, int h, int *mirror) {
    static Tg2CarArt art[TG2_OBJECT_COUNT];
    return objects_on() ? known_art(tg2_object_art, art, TG2_OBJECT_COUNT, texels, w, h, mirror) : NULL;
}
/* One drawing at a time: the name does not change during a race. */
static const Tg2CarArt *name_vector(const unsigned char *texels, int w, int h, int left) {
    enum { CELLS = 12 };
    static char shown[CELLS + 1];
    static Tg2CarArt art;
    char name[CELLS + 1];
    int count = 0;
    if (h != 8 || left % 8 || w > CELLS * 8) return NULL;
    for (int x = 0; x < w; x += 8) {
        unsigned char cell[64] = {0};
        int ink = 0;
        for (int i = 0; i < 64; ++i) {
            if (x + i % 8 < w) cell[i] = texels[i / 8 * w + x + i % 8];
            ink |= cell[i];
        }
        name[count] = ink ? tg2_name_letter(tg2_art_hash(cell, 8, 8)) : ' ';
        if (!name[count++]) return NULL;
    }
    name[count] = 0;
    if (art.samples && art.width == w && !strcmp(name, shown)) return &art;
    Art a = {calloc((size_t)w * Q, (size_t)h * Q), w, h, NULL, NULL};
    if (!a.samples) return NULL;
    tg2_name_draw(&a, name);
    free((void *)art.samples);
    art = (Tg2CarArt){w, h, a.samples};
    strcpy(shown, name);
    return &art;
}
const Tg2CarArt *tg2_message_vector(const unsigned char *texels, int w, int h, int left) {
    static Tg2CarArt art[TG2_MESSAGE_COUNT];
    int mirror;
    if (!tg2_hud_active()) return NULL;
    const Tg2CarArt *found = known_art(tg2_message_art, art, TG2_MESSAGE_COUNT, texels, w, h, &mirror);
    return found && !mirror ? found : name_vector(texels, w, h, left);
}
const Tg2CarArt *tg2_shaft_vector(const unsigned char *texels, int w, int h) {
    enum { KEPT = 8, WIDEST = 16 };
    static struct { unsigned char row[WIDEST]; Tg2CarArt art; } kept[KEPT];
    static int count;
    unsigned char row[WIDEST] = {0};
    if (!objects_on() || w > WIDEST) return NULL;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            if (!y) row[x] = texels[x] & 15u;
            else if ((texels[y * w + x] & 15u) != row[x]) return NULL;
        }
    for (int i = 0; i < count; ++i)
        if (kept[i].art.width == w && !memcmp(kept[i].row, row, sizeof row)) return &kept[i].art;
    if (count == KEPT) return NULL;
    unsigned char *samples = malloc((size_t)w * Q);
    if (!samples) return NULL;
    for (int x = 0; x < w * Q; ++x) samples[x] = row[x / Q];
    memcpy(kept[count].row, row, sizeof row);
    kept[count].art = (Tg2CarArt){w, 0, samples};
    return &kept[count++].art;
}
