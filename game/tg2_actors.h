/* tg2_actors.h — read-only actor snapshots and the N x actor painter
 * (docs/HIGHRES.md §3, §14, S4). */
#pragma once

#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

struct GVDP;
struct GVDPRasterRow;
struct Tg2RowState;

enum { TG2_MAX_ACTORS = 160, TG2_MAX_MODEL_PIECES = 1280 };

/* One sprite piece of a model, relative to the object's anchor (X centre,
 * Y base line): the same fields the mapper would put in the SAT. */
typedef struct Tg2ModelPiece {
    short dx, dy;
    unsigned short attr;
    unsigned char size, pad;
} Tg2ModelPiece;

/* One promoted object, latched at the mapper entry ($B584). Everything the
 * painter needs is copied here; nothing is looked up in live guest memory at
 * presentation time. */
typedef struct Tg2Actor {
    double x, y;                 /* sub-pixel anchor, screen coordinates      */
    double continuous;         /* projection / fixed model-0 reference      */
    double projection, depth;   /* unrounded scale and depth + fraction      */
    short lateral;              /* projection input                         */
    unsigned short object;      /* car number or moving-scenery slot         */
    unsigned identity;          /* scenery world depth (16.16), or car slot  */
    unsigned record;
    short gx, gy;               /* guest integer anchor                      */
    float clip;                 /* first hidden row; between two in between  */
    unsigned short first_piece; /* scene piece index when it started (depth) */
    unsigned short scale, scale4;
    unsigned short guest_first, guest_count, model_first, model_count;
    /* Compound poles (kinds $83/$84/$BD, task 38): model_* is the head's
     * model 0, shaft_* the shaft segment's model 0. */
    unsigned short shaft_first, shaft_count, shaft_guest_first, shaft_guest_count;
    unsigned char kind, guest_model, model, level, path, high, fallback, car;
    unsigned char compound;
    unsigned char player;       /* the player's own car: vector or native    */
    /* Compound poles: the scale for their height (see pole_art). */
    double height_scale;
} Tg2Actor;

typedef struct Tg2ActorSet {
    unsigned count, piece_count, dropped, native_objects;
    Tg2Actor actors[TG2_MAX_ACTORS];
    Tg2ModelPiece pieces[TG2_MAX_MODEL_PIECES];
} Tg2ActorSet;

/* S4 is on: render scale above 1 (TG2_ACTORS=0 keeps the S3 picture, for
 * qualification A/B runs only). */
int tg2_actors_active(void);
/* Qualification only: TG2_ACTOR_LOG=path writes the LOD evidence stream. */
int tg2_actors_logging(void);

/* Pre-instruction hook sites (game.toml): $B314 projection input,
 * $B42E/$B4D6 right after `swap d1`, $B584 mapper, $B5FA mapping header. */
void tg2_actors_latch(uint32_t pc);
void tg2_actors_begin(Tg2ActorSet *set);
/* Returns the new actor's index, or -1 when the object stays native. `set`
 * may be NULL (evidence log only). `wrap` corrects a projected X that left
 * the game's 16 bits (tg2_video_scene.c). */
int tg2_actors_object(Tg2ActorSet *set, unsigned piece_index, int wrap);
void tg2_actors_log_header(void);
void tg2_actors_frame(uint64_t frame);
void tg2_actors_reset(void);

/* Once per presented picture, before its rows: rasterise the models of the
 * displayed set from the displayed VRAM and fix each actor's size. A NULL set
 * clears the prepared picture. */
void tg2_actors_prepare(const struct GVDP *v, const Tg2ActorSet *set);
/* In dry races the player's car is not a sprite: it is plane-A art. Take it
 * out of a captured native row when it is painted as a vector. changed[x] is
 * set there, and low-priority sprites it covered (hi[x] = 0) no longer own
 * the pixel. */
void tg2_actors_strip_plane_car(const struct GVDP *v, int line, int nw, struct GVDPRasterRow *row,
                                const unsigned char *hi, unsigned short *owners, unsigned char *changed);
/* The nitro flame shares the raw sprites of the tyre marks (TG2_FRONT_TREAD).
 * Returns 1 when its pixels in SAT entry `link` (all but colour 5) are drawn as
 * a vector over the player's vector car, and so must leave the native row; 2
 * for the dust of a wheel, the shadow of a car in the air and the sprites of the
 * jumping car and of an on-screen message, whose pixels leave whatever their colour. */
int tg2_actors_flame(int link);
int tg2_actors_tread_sprite(unsigned attr, unsigned size, int line);
/* Whether actor `index` of the prepared set will be painted (its native
 * sprites may then be removed from the row). */
int tg2_actors_promoted(int index);
unsigned tg2_actors_dropped(void);
unsigned tg2_actors_native_objects(void);
/* Qualification: how many scene pieces the actor has, how many intersect the
 * native picture and how many of those the displayed SAT contains. */
void tg2_actors_note_sat(int index, unsigned pieces, unsigned inside, unsigned matched, unsigned position_mismatches);

void tg2_actors_note_native(unsigned piece, unsigned kind);
/* Whether a displayed native piece is where the guest put a piece of actor
 * `a`: its model at the anchor, or for a compound pole the native stacking
 * ($B9A2..$B9F2) of its level's shaft segments and head. */
int tg2_actors_piece_expected(const Tg2ActorSet *set, const Tg2Actor *a,
                              int x, int y, unsigned attr, unsigned size);

/* Canvas `front` value of the player's rolling-tyre marks: the raw 24x8
 * sprites at tiles $18F and $192, which paint single black pixels over the
 * tyres. A vector car draws them itself. */
enum { TG2_FRONT_TREAD = 65534 };
typedef struct Tg2ActorCanvas {
    uint32_t *pixels;
    int stride, width, scale, w1, origin, rows;
    const unsigned char *const *occluder;   /* per native row, w1 entries   */
    const unsigned short *const *front;     /* per native row, w1 entries   */
    const unsigned char *row_ok;            /* row was rendered actor-free  */
    const struct Tg2RowState *state;        /* per native row (palette)     */
} Tg2ActorCanvas;
/* Paint the prepared actors far to near into the finished N x picture:
 * everything but the player's resting vector car, then (player = 1) that car. */
void tg2_actors_paint(const Tg2ActorCanvas *canvas, int player);
/* The notice or speech bubble, over everything. */
void tg2_actors_paint_messages(const Tg2ActorCanvas *canvas);
/* Pieces of `kind` left native since start. */
unsigned tg2_actors_left_native(unsigned kind);
/* Pictures since start with a message as vectors, or left native, and the
 * hash of the last one not recognised. */
void tg2_actors_messages(unsigned *drawn, unsigned *native, unsigned *unknown);
/* Cars of the last paint drawn as vectors, and visible sprite cars left as pixels. */
void tg2_actors_cars(unsigned *vector, unsigned *native);
/* Roadside objects drawn since start: as vectors, and as scaled pixels. */
void tg2_actors_objects(unsigned *vector, unsigned *native);
/* Totals since start: frames of a crash (spin or rollover) and of the rollover
 * alone, dust and thrown-car shadows drawn, the same left native,
 * frames whose player car is no known drawing, frames of a jump. */
void tg2_actors_crash(unsigned *crash, unsigned *roll, unsigned *dust, unsigned *native_dust, unsigned *unknown, unsigned *jump);
/* JSON array of the prepared actors and the last paint's results. */
void tg2_actors_log(FILE *f);
int tg2_actors_json(char *out, int capacity);
int tg2_actors_stats_json(char *out, int capacity);

#ifdef __cplusplus
}
#endif
