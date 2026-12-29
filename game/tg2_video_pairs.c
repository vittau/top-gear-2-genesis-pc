/* Qualification: check the sprites of synthesized 60 fps pictures against the
 * object each one belongs to (TG2_PAIR_LOG=path, tools/tg2_pair_check.py).
 * It reads the recorded scenes and the finished positions, and draws nothing.
 *
 * C  a captured picture: scene used, scenes with the same SAT, changed tiles
 * O  every object of that picture at its real position
 * X  an object whose guest X left the 16-bit range of the projection
 * P  a synthesized picture: sprites checked, by layer
 * G  a margin sprite, not in the sprite table, moved into the native picture
 * D  an object of a synthesized picture where it was drawn (TG2_PAIR_DRAWN=1)
 * E  a sprite drawn outside the span between its object's two real positions,
 *    or paired with another object's sprite */
#include "tg2_video_internal.h"

#ifdef GEN_ENABLE_TRACE
enum { SPRITE_LAYER = 1, PIECE_LAYER, ACTOR_LAYER };
static FILE *pair_log(void) {
    static FILE *file;
    static int checked;
    if (!checked) {
        const char *path = getenv("TG2_PAIR_LOG");
        checked = 1;
        if (path && *path) file = fopen(path, "w");
    }
    return file;
}
static int sprite_partner[80], piece_partner[MAX_PIECES];
void tg2v_pairs_note(int sprite, int index, int partner) {
    if (sprite) sprite_partner[index] = partner;
    else piece_partner[index] = partner;
}

/* $B49A..$B4D2 multiplies 16-bit distances from the road centre; $B3D8..$B3F6
 * saturates them. Compare both with the same sum in full precision. */
static struct { int lateral, fraction; } projection;
void tg2v_pairs_projection(uint32_t pc) {
    FILE *f = pair_log();
    if (!f) return;
    if (pc == 0xB314) {
        projection.lateral = (int16_t)g_cpu.D[1];
        projection.fraction = g_cpu.D[2] & 65535;
    } else if (pc == 0xB42E || pc == 0xB4D6) {
        unsigned row = (g_cpu.D[0] & 65535) / 2, at = 0x1254 + 8 * row;
        double centre = (int16_t)tg2_word(g_ram, at);
        if (pc == 0xB42E)
            centre += ((int16_t)tg2_word(g_ram, at + 8) - centre) * projection.fraction / 65536.0;
        double scale4 = pc == 0xB42E ? (int16_t)g_cpu.D[4] : tg2_word(g_ram, 0x17E0) * 4.0;
        double x = ((projection.lateral - (int16_t)tg2_word(g_ram, 0x17F2)) * 4.0 - centre * 2) * scale4 / 65536;
        int guest = (int16_t)g_cpu.D[1];
        if (fabs(x - guest) >= 3)
            fprintf(f, "X,%llu,%02X,%u,%d,%.0f,%d,%d,%.1f\n", (unsigned long long)tg2v_present_frame,
                    tg2_word(g_ram, 0x187C) & 255, row, projection.lateral, centre,
                    pc == 0xB42E ? 1 : 2, guest + 128, x + 128);
    }
}
void tg2v_pairs_capture(const GVDP *v, const Picture *p, const Scene *history) {
    FILE *f = pair_log();
    if (!f) return;
    static unsigned char vram[65536];
    static int vram_valid;
    unsigned base = tg2_sat_entry(v, 0), newest = 0, same = 0, changed = 0;
    for (int i = 0; i < HISTORY; ++i) {
        const Scene *s = &history[i];
        unsigned k = 0;
        if (s->serial > newest) newest = s->serial;
        while (k < s->sat_size && s->sat[k] == v->vram[(base + k) & 65535]) ++k;
        same += s->serial && k && k == s->sat_size;
    }
    const Scene *s = &p->scene;
    for (unsigned i = 0; i < s->count; ++i) {
        const Piece *q = &s->pieces[i];
        unsigned from = (q->attr & 2047) * 32, size = (((q->size >> 2) & 3) + 1) * ((q->size & 3) + 1) * 32;
        if (from + size > 65536) size = 65536 - from;
        changed += q->part >= 0 && vram_valid && memcmp(vram + from, v->vram + from, size);
    }
    memcpy(vram, v->vram, sizeof vram);
    vram_valid = 1;
    fprintf(f, "C,%llu,%u,%u,%u,%u,%u,%u\n", (unsigned long long)p->frame, s->serial, newest, same,
            s->count, s->part_count, changed);
    for (unsigned i = 0; i < s->part_count; ++i)
        if (s->parts[i].first == (int)i)
            fprintf(f, "O,%llu,%02X,%u,%d,%d\n", (unsigned long long)p->frame, s->parts[i].kind,
                    s->parts[i].place, s->parts[i].x, s->parts[i].y);
}
/* The rows of one picture must share its sprite table and scenery tiles. */
void tg2v_pairs_row(const Picture *p, int line) {
    FILE *f = pair_log();
    if (!f || line != PRESENT_ROWS - 1) return;
    const GVDP *top = &p->row[0];
    const Scene *s = &p->scene;
    int sat_rows = 0, tile_rows = 0;
    for (int y = 1; y <= line; ++y) {
        const GVDP *row = &p->row[y];
        unsigned a = tg2_sat_entry(top, 0), b = tg2_sat_entry(row, 0);
        sat_rows += a != b || memcmp(top->vram + a, row->vram + b, 512);
        if (y != line) continue;
        for (unsigned i = 0; i < s->count; ++i) {
            const Piece *q = &s->pieces[i];
            unsigned from = (q->attr & 2047) * 32;
            tile_rows += q->part >= 0 && from < 65536 - 512 && memcmp(top->vram + from, row->vram + from,
                (size_t)((((q->size >> 2) & 3) + 1) * ((q->size & 3) + 1)) * 32);
        }
    }
    if (sat_rows || tile_rows)
        fprintf(f, "R,%llu,%d,%d\n", (unsigned long long)p->frame, sat_rows, tile_rows);
}

/* The same part of the same object, or its anchor when that part is gone or
 * has changed its size. */
static const ScenePart *counterpart(const Scene *s, const ScenePart *own) {
    const ScenePart *anchor = NULL;
    for (unsigned i = 0; i < s->part_count; ++i) {
        const ScenePart *q = &s->parts[i];
        if (q->place != own->place) continue;
        if (q->record == own->record && q->nth == own->nth && q->model == own->model) return q;
        if (q->first == (int)i) anchor = q;
    }
    return anchor;
}
static int outside(int drawn, int from, int to) {
    int low = from < to ? from : to, high = from < to ? to : from;
    return drawn < low ? low - drawn : drawn > high ? drawn - high : 0;
}
static struct { unsigned checked, wrong, off, moved, held; } layer_total[4];
static void check(int layer, const Scene *near, const Scene *far, int part, int partner_part,
                  int x, int y, int drawn_x, int drawn_y, unsigned size) {
    FILE *f = pair_log();
    const ScenePart *own = &near->parts[part], *other = counterpart(far, own);
    int far_x = x, far_y = y;
    if (other) {
        const ScenePart *from = own;
        if (other->record != own->record || other->nth != own->nth || other->model != own->model) from = &near->parts[own->first];
        far_x += other->x - from->x;
        far_y += other->y - from->y;
    }
    const ScenePart *partner = partner_part >= 0 ? &far->parts[partner_part] : NULL;
    int w = size ? (((size >> 2) & 3) + 1) * 8 : 0;
    int off_x = outside(drawn_x, x, far_x), off_y = outside(drawn_y, y, far_y);
    int wrong = partner && partner->place != own->place;
    ++layer_total[layer].checked;
    layer_total[layer].wrong += wrong != 0;
    layer_total[layer].off += off_x || off_y;
    int moved = x != far_x || y != far_y;
    layer_total[layer].moved += moved;
    layer_total[layer].held += moved && drawn_x == x && drawn_y == y;
    if (!wrong && !off_x && !off_y) return;
    int seen = layer == SPRITE_LAYER ? drawn_x > -w && drawn_x < 256 :
        layer == PIECE_LAYER ? (drawn_x > -72 - w && drawn_x < 0) || (drawn_x + w > 256 && drawn_x < 328) :
        drawn_x > -72 && drawn_x < 328;
    fprintf(f, "E,%c,%llu,%llu,%llu,%u,%u,%02X,%u,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\n",
            " SMA"[layer], (unsigned long long)tg2v_present_frame,
            (unsigned long long)tg2v_from_picture->frame, (unsigned long long)tg2v_to_picture->frame,
            tg2v_phase_num, tg2v_phase_den, own->kind, own->place, own->nth, other != NULL, x, y, drawn_x, drawn_y, far_x, far_y,
            partner ? (int)partner->place : -1, off_x, off_y, seen && drawn_y > -32 && drawn_y < 208);
}
static int synthesized(void) {
    return pair_log() && tg2v_phase_num && tg2v_phase_num < tg2v_phase_den;
}
void tg2v_pairs_pieces(const Scene *mixed, int nearer_b) {
    if (!synthesized()) return;
    const Scene *near = nearer_b ? &tg2v_to_picture->scene : &tg2v_from_picture->scene;
    const Scene *far = nearer_b ? &tg2v_from_picture->scene : &tg2v_to_picture->scene;
    memset(layer_total, 0, sizeof layer_total);
    for (unsigned i = 0; i < near->count; ++i) {
        const Piece *p = &near->pieces[i], *m = &mixed->pieces[i];
        int partner = piece_partner[i];
        if (p->part >= 0)
            check(PIECE_LAYER, near, far, p->part, partner >= 0 ? far->pieces[partner].part : -1,
                  p->x, p->y, m->x, m->y, p->size);
        static int drawn = -1;
        if (drawn < 0) drawn = getenv("TG2_PAIR_DRAWN") != NULL;
        if (drawn && p->part >= 0 && (!i || near->pieces[i - 1].part != p->part)) {
            const ScenePart *part = &near->parts[p->part];
            fprintf(pair_log(), "D,%llu,%02X,%u,%d,%d,%d\n", (unsigned long long)tg2v_present_frame,
                    part->kind, part->place, part->nth, part->x + m->x - p->x, part->y + m->y - p->y);
        }
        int w = (((p->size >> 2) & 3) + 1) * 8;
        if ((p->x >= 256 && m->x < 256) || (p->x + w <= 0 && m->x + w > 0))
            fprintf(pair_log(), "G,%llu,%02X,%d,%d,%d,%d\n", (unsigned long long)tg2v_present_frame, p->kind,
                    p->x, m->x, m->y, p->x >= 256 ? 256 - m->x : m->x + w);
    }
    for (unsigned i = 0; i < near->actors.count; ++i) {
        const Tg2Actor *a = &near->actors.actors[i], *m = &mixed->actors.actors[i];
        if (near->actor_part[i] >= 0)
            check(ACTOR_LAYER, near, far, near->actor_part[i], -1, a->gx, a->gy, m->gx, m->gy, 0);
    }
}
void tg2v_pairs_sprites(const GVDP *row, int line, int nearer_b) {
    if (line != 100 || !synthesized()) return;
    const Scene *near = nearer_b ? &tg2v_to_picture->scene : &tg2v_from_picture->scene;
    const Scene *far = nearer_b ? &tg2v_from_picture->scene : &tg2v_to_picture->scene;
    for (Tg2Sat s = {0, 64}; s.left && s.link < 64; tg2_sat_advance(row, &s)) {
        int piece = near->count ? near->sat_piece[s.link] : -1, partner = sprite_partner[s.link];
        if (piece < 0 || near->pieces[piece].part < 0) continue;
        const Piece *p = &near->pieces[piece];
        int other = partner >= 0 && far->count ? far->sat_piece[partner] : -1;
        unsigned e = tg2_sat_entry(row, s.link);
        check(SPRITE_LAYER, near, far, p->part, other >= 0 ? far->pieces[other].part : -1, p->x, p->y,
              (int)(tg2_word(row->vram, e + 6) & 511) - 128, (int)(tg2_word(row->vram, e) & 1023) - 128, p->size);
    }
    FILE *f = pair_log();
    fprintf(f, "P,%llu,%llu,%llu,%u,%u", (unsigned long long)tg2v_present_frame,
            (unsigned long long)tg2v_from_picture->frame, (unsigned long long)tg2v_to_picture->frame,
            tg2v_phase_num, tg2v_phase_den);
    for (int i = SPRITE_LAYER; i < 4; ++i)
        fprintf(f, ",%u,%u,%u,%u,%u", layer_total[i].checked, layer_total[i].wrong, layer_total[i].off,
                layer_total[i].moved, layer_total[i].held);
    fputc('\n', f);
}
#endif
