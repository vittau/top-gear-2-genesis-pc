/* Private video implementation contract. These names are shared only by the
 * canvas, scene, world/HUD, raster, presentation and diagnostic modules.
 * Public game/runner interfaces remain in tg2_video.h. */
#pragma once
#include "tg2_video.h"
#include "tg2_sky.h"
#include "tg2_highres.h"
#include "tg2_actors.h"
#include "tg2_hud.h"
#include "tg2_effects.h"
#include "cmd_server.h"
#include "genesis_runtime.h"
#include "tg2_race.h"
#include "tg2_video_reads.h"
#include "tg2_road_phase.h"
#include "video/genesis_dac.h"
#include "video/genesis_vdp.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


enum { CROP_TOP = 8, CROP_BOTTOM = 16, CROP_BANDS = CROP_TOP + CROP_BOTTOM };
enum { MAX_PIECES = 2048, HISTORY = 4 };
/* One mapper call ($B584) for an entry of the track's object list or a rival
 * (kind 0, `place` CAR_PLACE and its slot in the list of cars). The game keeps
 * one entry for every four depth rows, so `place` (the entry's distance along
 * the track, in entries) names the object in every picture. `record` and
 * `nth` tell a compound object's parts apart: a pole's shaft segments from the
 * ground up, and its head. An object's first part stands at its anchor, and the
 * others on it. A banner ($8A) stands on two columns: after a first call that
 * draws nothing, $BB4E..$BB6E draws them in turns, left and right, going up. */
enum { MAX_PARTS = 512,             /* 32 entries are in sight at most      */
       CAR_PLACE = 1 << 16 };       /* beyond every entry of a track        */
typedef struct {
    unsigned place, record;
    short x, y, first, nth;     /* anchor; the object's first part          */
    short foot;                 /* the part it stands on                    */
    short lateral;              /* where it stands across the road          */
    unsigned char kind, model;  /* model: its distance level                */
} ScenePart;
/* The object is in the same place in both pictures. The few that walk ($81,
 * $86) keep their lateral position in a signed byte, times 32: when it wraps,
 * they start again from the other side of the road. */
static inline int tg2v_same_object(const ScenePart *a, const ScenePart *b) {
    return a->place == b->place && abs(a->lateral - b->lateral) < 4096;
}
/* The part that `part` of `a` stands on, looked for in `b`: is it number j? */
static inline int tg2v_same_foot(const ScenePart *part, const ScenePart *b, int j) {
    return b[j].first + part->foot - part->first == j;
}
typedef struct {
    int x, y;
    unsigned attr, size;
    int actor;
    short part;                 /* its part, or -1: the player's car        */
    unsigned char kind, beside; /* beside: the game's horizontal cull took it */
} Piece;
/* The V-ints whose physics a picture shows; 0 when its build was not seen.
 * The game copies the view, the cars and the road's inputs at the start of the
 * build. The skyline is one picture older: its heading ($FF18DE) comes from
 * the V-int, which has only seen the view of the picture before. */
typedef struct {
    uint64_t sampled, sky_sampled;
    unsigned sky;               /* plane-B scroll of the skyline            */
} PictureTime;
typedef struct {
    Piece pieces[MAX_PIECES];
    ScenePart parts[MAX_PARTS];
    short actor_part[TG2_MAX_ACTORS];
    unsigned part_count;
    Tg2ActorSet actors;
    short sat_piece[64];
    unsigned count, serial, sat_size;
    PictureTime time;
    unsigned char sat[512];
    /* Start/finish banner ($8A): unclipped edges, native pixels from the
     * screen centre (hook $BA26). */
    double banner_left, banner_right;
    int banner;
    Tg2Tunnel tunnel;            /* projected portals (tg2_effects.h) */
} Scene;
enum { PRESENT_HISTORY = 8, PRESENT_ROWS = 224 };
/* A picture appears when the next one is sampled, so the newer end of a pair
 * is there two builds after the older one was sampled: 3 + 3 V-ints, less the
 * one that has passed. The skyline needs one build more. */
enum { PRESENT_DELAY = 5, SKY_DELAY = PRESENT_DELAY + 3 };
typedef struct { int left, right, valid; } RoadGeometry;
typedef struct {
    GVDP row[PRESENT_ROWS];
    RoadGeometry road[PRESENT_ROWS];
    Scene scene;
    Tg2RoadPhase phase;          /* the emitter inputs of this picture */
    PictureTime time;
    int valid;
} Picture;
typedef struct {
    int ha, hb, va, vb;
    unsigned a, b;
} Tg2VideoScrollRow;
typedef struct {
    unsigned char reg[24];
    unsigned short vsram[2], cram[64];
} Tg2VideoTopRow;

extern int tg2v_actor_audit;
extern int tg2v_actor_free;
#ifdef GEN_ENABLE_TRACE
extern int tg2v_reference_pass;
#else
#define tg2v_reference_pass 0
#endif
extern unsigned short *tg2v_actor_front;
void tg2v_actor_native_row(const GVDP *v,int line,int nw,const uint32_t *native,
                              uint32_t *out,GVDPRasterRow *free_row,unsigned short *owners);
extern unsigned char *tg2v_actor_occluder;
extern unsigned long long tg2v_actor_rows, tg2v_actor_row_mismatches;
void tg2v_audit_margins(const GVDP *v, int line, const uint32_t *native,
                          int nw, const uint32_t *out, int w);
extern int tg2v_synthesizing;
int tg2v_compose_presented(uint32_t *pixels, int stride, int width,
                             int native_w, int native_h);
int tg2v_configure(const char *s);
extern int tg2v_crop_bottom_ok;
extern unsigned tg2v_crop_frames, tg2v_crop_withheld;
extern int tg2v_crop_race_ok;
extern int tg2v_crop_top_rows;
void tg2v_draw_scanline(const GVDP *v, int line, const uint32_t *native, int nw, uint32_t *out,
                     int w);
int tg2v_enabled(void);
extern unsigned char *tg2v_filter_foreground;
extern const GVDPRasterRow *tg2v_filter_layers;
int tg2v_foreground_at(const GVDPRasterRow *r, int x);
extern unsigned tg2v_wide_lines, tg2v_native_lines, tg2v_frame_margin_pixels;
extern Picture *tg2v_from_picture, *tg2v_to_picture;
const Scene *tg2v_nearer_scene(void);
extern int tg2v_hide_overscan;
extern int tg2v_highres_wanted;
extern unsigned tg2v_hud_plane_pixels, tg2v_hud_marker_pixels, tg2v_hud_sprite_pixels;
int tg2v_hud_region(int x, int side);
void tg2v_hud_row(const GVDP *v, int line, int ha, int hb, int va, int vb,
                    unsigned ba, unsigned bb, const uint32_t *pal, int nw,
                    uint32_t *out, int w);
int tg2v_hud_tile(unsigned attr);
extern int tg2v_last_frame_race;
extern unsigned tg2v_serial, tg2v_overflow, tg2v_matched_pieces, tg2v_margin_pieces;
extern int tg2v_mode;
extern unsigned short tg2v_owners[256];
extern unsigned tg2v_pa_extend_mask;
extern int tg2v_pa_extend_left, tg2v_pa_extend_right;
extern unsigned tg2v_phase_num, tg2v_phase_den;
unsigned tg2v_pixel(const GVDP *v, unsigned base, int x, int y, unsigned *attr);
void tg2v_plane_a_margins(const GVDP *v, int line, const uint32_t *native,
                            int nw, const uint32_t *pal, uint32_t *out, int w,
                            int ha, int va, unsigned ba);
void tg2v_prepare_actors(const GVDP *v);
extern uint64_t tg2v_present_frame;
int tg2v_present_window(int native_w, int native_h, int *first, int *last);
void tg2v_presentation_clear(void);
extern int tg2v_presented_cropped;
int tg2v_promoted_sat(int link);
extern int tg2v_race60;
extern unsigned long long tg2v_phase_rows, tg2v_phase_family_kept;
int tg2v_renderer_enabled(void);
int tg2v_road_x(int nx, int scroll, int py);
extern Tg2VideoScrollRow tg2v_rows[240];
void tg2v_scanline(const GVDP *v, int line, const uint32_t *native, int nw,
                     uint32_t *out, int w);
void tg2v_select_scene(const GVDP *v);
const PictureTime *tg2v_newest_time(void);
/* Whether row `y` of a sprite put at `x` has a pixel in the native 256. */
int tg2v_row_in_native(const GVDP *v, const Piece *p, int x, int y);
/* Qualification only (tg2_video_pairs.c, TG2_PAIR_LOG=path): where every
 * drawn sprite of a synthesized picture came from, against its own object. */
#ifdef GEN_ENABLE_TRACE
const Scene *tg2v_scene_history(void);
void tg2v_pairs_projection(uint32_t pc, int wrap);
void tg2v_pairs_capture(const GVDP *v, const Picture *p, const Scene *scenes);
void tg2v_pairs_row(const Picture *p, int line);
void tg2v_pairs_pieces(const Scene *mixed, int nearer_b);
const Scene *tg2v_mixed_scene(void);
void tg2v_pairs_sprites(const GVDP *row, int line, int nearer_b);
void tg2v_pairs_built(const Scene *s);
void tg2v_pairs_vint(void);
void tg2v_pairs_time(void);
void tg2v_pairs_finished(const uint32_t *pixels, int stride, int width, int scale);
void tg2v_pairs_sky(int line, const Picture *from, const Picture *to, unsigned num, unsigned den, unsigned row, unsigned drawn);
#endif
/* 60 fps: hand the farther endpoint to the effects painter. */
void tg2v_blend_effects(void);
extern const Scene *tg2v_shown;
int tg2v_get_hide_overscan(void);
int tg2v_get_hud_mode(void);
extern Tg2VideoTopRow tg2v_top_rows[8];
unsigned tg2v_weather_pixel(const GVDP *v, int line, int nx,
                              int ha, int va, unsigned ba);
int tg2v_width(int dw, int dh, int nw, int nh);
int tg2v_window_at(const GVDP *v, int line, int x);
unsigned tg2v_window_margins(const GVDP *v, int line, const uint32_t *native,
                           int nw, uint32_t *out, int w);
