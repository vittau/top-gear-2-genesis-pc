/* tg2_vector.h — flat polygons for the cars redrawn at N x (docs/HIGHRES.md §17). */
#pragma once

#include "tg2_cars.h"

enum { Q = TG2_CAR_SAMPLES, SHADOW = TG2_CAR_SHADOW, MAX_POINTS = 48 };

/* `map` places parts given in the straight car's coordinates (x from, x to;
 * piecewise linear, ends with from < 0). NULL = unchanged. */
typedef struct { float from, to; } Map;
typedef struct {
    unsigned char *samples;
    int width, height;
    const Map *map;
    const unsigned char *texels;    /* the native drawing, colours only, not mirrored */
} Art;

/* All in native pixel units; colour 0 cuts a hole. */
void tg2_art_fill(Art *a, int colour, const double (*p)[2], int count);
void tg2_art_poly(Art *a, int colour, const float *v, int values);
int tg2_art_stroke(float *out, double width, const float *v, int values);
void tg2_art_line(Art *a, int colour, double width, const float *v, int values);
void tg2_art_ellipse(Art *a, int colour, double x, double y, double rx, double ry);
/* Part of an ellipse as a line, angles in degrees clockwise from the right. */
void tg2_art_arc(Art *a, int colour, double width, double x, double y, double rx, double ry, double from, double to);

/* The same shape on the left half and mirrored on the right one. */
void tg2_art_both(Art *a, int colour, const float *v, int values);
void tg2_art_both_line(Art *a, int colour, double width, const float *v, int values);

#define VALUES(...) (const float[]){__VA_ARGS__}, (int)(sizeof((const float[]){__VA_ARGS__}) / sizeof(float))
#define P(colour, ...) tg2_art_poly(a, colour, VALUES(__VA_ARGS__))
#define LINE(colour, width, ...) tg2_art_line(a, colour, width, VALUES(__VA_ARGS__))

/* The crash spin (tg2_spin.c): eight drawings from the rear quarter to the front. */
enum { TG2_SPIN_COUNT = 8 };
typedef struct { int width, height; unsigned hash; void (*draw)(Art *a); } Tg2KnownArt;
extern const Tg2KnownArt tg2_spin_art[TG2_SPIN_COUNT];
/* The rollover (tg2_roll.c). */
enum { TG2_ROLL_COUNT = 9 };
extern const Tg2KnownArt tg2_roll_art[TG2_ROLL_COUNT];
/* The jump (tg2_jump.c). */
enum { TG2_JUMP_COUNT = 5 };
extern const Tg2KnownArt tg2_jump_art[TG2_JUMP_COUNT];
/* Roadside objects (tg2_plants.c, tg2_objects.c). */
/* Rows from `rows` on (trunk, shadow) are left out. */
void tg2_art_leaves(Art *a, double length, double width, int style, int rows);
void tg2_art_stone(Art *a);
enum { TG2_OBJECT_COUNT = 35 };
extern const Tg2KnownArt tg2_object_art[TG2_OBJECT_COUNT];
/* On-screen messages (tg2_message.c). */
enum { TG2_MESSAGE_COUNT = 32 };
extern const Tg2KnownArt tg2_message_art[TG2_MESSAGE_COUNT];
/* The player's name: the letter an 8x8 cell shows (0 = unknown), and its drawing. */
char tg2_name_letter(unsigned hash);
void tg2_name_draw(Art *a, const char *name);
