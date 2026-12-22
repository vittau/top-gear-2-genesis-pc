/* tg2_effects.h — plane-A race effects at N x: weather and tunnels
 * (docs/HIGHRES.md §16, task 46). */
#pragma once

#include "video/genesis_vdp.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct Tg2ActorCanvas;

/* What the tunnel routines projected for one picture (hooks at $BD2C, $BEFE,
 * $C46E, $CA78 and $CBDE): portal centre from the screen centre, and the
 * depth scale whose fraction the game drops. */
enum { TG2_MAX_PORTALS = 8 };
typedef struct Tg2Tunnel {
    unsigned count;
    struct { short centre; unsigned short scale; } portal[TG2_MAX_PORTALS];
} Tg2Tunnel;
void tg2_tunnel_capture(Tg2Tunnel *tunnel);

/* TG2_EFFECTS_VECTOR=0 keeps the native effects (A/B only). */
int tg2_effects_active(void);
void tg2_effects_reset(void);
/* First row of a picture: the weather map and whether a tunnel is shown. */
void tg2_effects_prepare(const GVDP *v, const Tg2Tunnel *tunnel);
/* This picture's plane-A weather is redrawn (its native texels must go). */
int tg2_effects_weather(void);
/* Take the redrawn plane-A texels out of a captured row, setting changed[x].
 * front[x]: a native high-priority sprite stays over the effects there. */
void tg2_effects_strip_row(const GVDP *v, int line, int nw, GVDPRasterRow *row,
                           const unsigned char *front, unsigned char *changed);
/* The row's plane-A tunnel is redrawn, margins included. */
int tg2_effects_tunnel_row(int line);
/* The row lost its plane-A texels to the effects painter. */
int tg2_effects_stripped(int line);
/* The other 60 fps endpoint: tunnel edges move between both. `row` returns
 * that picture's VDP state for a line; NULL = no interpolation. */
void tg2_effects_blend(const GVDP *(*row)(int line), const Tg2Tunnel *tunnel, double amount);
/* Paint over the finished world, under the HUD. */
void tg2_effects_paint(const struct Tg2ActorCanvas *canvas);
int tg2_effects_json(char *out, int capacity);

#ifdef __cplusplus
}
#endif
