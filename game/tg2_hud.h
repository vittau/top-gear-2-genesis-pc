/* tg2_hud.h — vector race HUD at N x (docs/HIGHRES.md §16, task 46).
 *
 * The cartridge copies every HUD piece uncompressed from fixed ROM art into
 * fixed VRAM tiles. Each displayed piece is recognised by comparing the
 * displayed VRAM with that ROM art and is redrawn as polygons at the output
 * resolution. A piece that is not recognised keeps its native pixels. */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct GVDP;
struct Tg2ActorCanvas;

/* Render scale above 1 (TG2_HUD_VECTOR=0 keeps the native HUD, A/B only). */
int tg2_hud_active(void);
void tg2_hud_reset(void);
/* First row of a presented picture: recognise the displayed pieces. */
void tg2_hud_prepare(const struct GVDP *v);
/* Whether a name-table/SAT attribute shows a tile this picture redraws. */
int tg2_hud_vector_tile(unsigned attr);
/* That tile is on the picture at 1x canvas position x,y (its top left). */
void tg2_hud_note(unsigned attr, int x, int y);
/* Paint the noted tiles over the finished N x picture. */
void tg2_hud_paint(const struct Tg2ActorCanvas *canvas);
int tg2_hud_json(char *out, int capacity);

#ifdef __cplusplus
}
#endif
