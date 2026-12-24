/* tg2_cars.h — the cars redrawn as vectors at N x (docs/HIGHRES.md §17). */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

enum { TG2_CAR_SAMPLES = 24, TG2_CAR_SHADOW = 15 };   /* samples per native pixel */

/* floor() and ceil() are library calls on baseline x86-64, too slow per pixel. */
static inline int tg2_floor(double v) { int i = (int)v; return i - (v < i); }
static inline int tg2_ceil(double v) { int i = (int)v; return i + (v > i); }

/* One drawing: palette-line colour per sample (0 = clear, TG2_CAR_SHADOW =
 * half-transparent ground shadow), row by row. */
typedef struct Tg2CarArt {
    int width, height;          /* native pixels */
    const unsigned char *samples;
} Tg2CarArt;

/* How a native drawing is recognised: FNV-1a of its colours. */
unsigned tg2_art_hash(const unsigned char *texels, int w, int h);
/* The vector drawing for a native car model given as w*h texels (low nibble =
 * colour), or NULL when it is not one of the known drawings (three while
 * driving, eight in the crash spin, nine in the rollover, five
 * in a jump). *mirror is set when the model is the mirrored drawing. TG2_CAR_VECTOR=0 disables. */
const Tg2CarArt *tg2_car_vector(const unsigned char *texels, int w, int h, int *mirror);
/* The same for one nitro flame (colours 11 and 12 only, cropped to its pixels). */
const Tg2CarArt *tg2_flame_vector(const unsigned char *texels, int w, int h, int *mirror);
/* The same for what a wheel throws up: smoke, clods or sparks, as the whole
 * 16x16 sprite, unmirrored. */
enum { TG2_DUST_SIZE = 16 };
const Tg2CarArt *tg2_dust_vector(const unsigned char *texels);
/* The shadow under a car in the air (64x8 in the rollover, 48x16 in a jump):
 * its checkered pixels become one half-transparent shape. NULL when they are
 * anything else. */
const Tg2CarArt *tg2_air_shadow_vector(const unsigned char *texels, int w, int h);
/* The same for signs, barrels, plants and pole heads (tg2_objects.c).
 * TG2_OBJECT_VECTOR=0 disables. */
const Tg2CarArt *tg2_object_vector(const unsigned char *texels, int w, int h, int *mirror);
/* The same for on-screen messages and speech bubbles (tg2_message.c), whose
 * texels are the message cropped to its pixels, `left` columns into its
 * sprites. TG2_HUD_VECTOR=0 disables. */
const Tg2CarArt *tg2_message_vector(const unsigned char *texels, int w, int h, int left);
/* The shaft of a pole: straight bands from top to bottom, whatever its height.
 * The drawing has height 0: one row of samples for all rows. */
const Tg2CarArt *tg2_shaft_vector(const unsigned char *texels, int w, int h);

#ifdef __cplusplus
}
#endif
