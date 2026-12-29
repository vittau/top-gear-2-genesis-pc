/* Qualification: check the sprites of synthesized 60 fps pictures against the
 * object each one belongs to (TG2_PAIR_LOG=path, tools/tg2_pair_check.py).
 * It reads the recorded scenes and the finished positions, and draws nothing.
 *
 * C  a captured picture: scene used, scenes with the same SAT, changed tiles
 * O  every object of that picture at its real position
 * X  an object recorded away from its X in full precision
 * P  a synthesized picture: sprites checked, by layer
 * H  a sprite with pixels in the native picture that the display does not
 *    reach, on lines that both real pictures show (one that has it beside the
 *    native 256 pixels counts as showing it): lines lost, and what ended the
 *    walk of the sprite table there
 * D  a part of an object where a synthesized picture has it, and whether it
 *    is the one that stands at the object's place (TG2_PAIR_DRAWN=1)
 * V  every V-int of a race: the physics' own position, the sky's heading and
 *    the cars' positions, after that V-int's physics
 * S  a picture the game has built: the V-int it copied its positions at, and
 *    those copies
 * T  a frame on the screen: the two pictures it lies between, and how far
 * K  the sky of that frame: its two pictures, how far, and the scroll
 * N  a finished race frame: what was drawn that is not an actor (at N x), as
 *    vectors or left native. TG2_ACTOR_TRACE has the actors
 * E  a sprite drawn outside the span between its object's two real positions */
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
/* $B49A..$B4D2 multiplies 16-bit distances from the road centre; $B3D8..$B3F6
 * saturates them. Compare both with the same sum in full precision. */
static struct { int lateral, fraction; } projection;
void tg2v_pairs_projection(uint32_t pc, int wrap) {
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
        int guest = (int16_t)g_cpu.D[1] + wrap;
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
    fprintf(f, "C,%llu,%u,%u,%u,%u,%u,%u\n", (unsigned long long)p->time.sampled, s->serial, newest, same,
            s->count, s->part_count, changed);
    for (unsigned i = 0; i < s->part_count; ++i)
        if (s->parts[i].first == (int)i)
            fprintf(f, "O,%llu,%02X,%u,%d,%d\n", (unsigned long long)p->time.sampled, s->parts[i].kind,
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
        fprintf(f, "R,%llu,%d,%d\n", (unsigned long long)p->time.sampled, sat_rows, tile_rows);
}

/* The same part of the same object, or its anchor when that part is gone or
 * has changed its size. */
static const ScenePart *counterpart(const Scene *s, const ScenePart *own) {
    const ScenePart *anchor = NULL;
    for (unsigned i = 0; i < s->part_count; ++i) {
        const ScenePart *q = &s->parts[i];
        if (!tg2v_same_object(q, own)) continue;
        if (q->record == own->record && q->nth == own->nth && q->model == own->model) return q;
        if (tg2v_same_foot(own, s->parts, (int)i)) anchor = q;
    }
    return anchor;
}
static int outside(int drawn, int from, int to) {
    int low = from < to ? from : to, high = from < to ? to : from;
    return drawn < low ? low - drawn : drawn > high ? drawn - high : 0;
}
static struct { unsigned checked, off, moved, held; } layer_total[4];
static void check(int layer, const Scene *near, const Scene *far, int part, int x, int y, int drawn_x, int drawn_y, unsigned size) {
    FILE *f = pair_log();
    const ScenePart *own = &near->parts[part], *other = counterpart(far, own);
    int far_x = x, far_y = y;
    if (other) {
        const ScenePart *from = own;
        if (other->record != own->record || other->nth != own->nth || other->model != own->model) from = &near->parts[own->foot];
        far_x += other->x - from->x;
        far_y += other->y - from->y;
    }
    int w = size ? (((size >> 2) & 3) + 1) * 8 : 0;
    int off_x = outside(drawn_x, x, far_x), off_y = outside(drawn_y, y, far_y);
    ++layer_total[layer].checked;
    layer_total[layer].off += off_x || off_y;
    int moved = x != far_x || y != far_y;
    layer_total[layer].moved += moved;
    layer_total[layer].held += moved && drawn_x == x && drawn_y == y;
    if (!off_x && !off_y) return;
    int seen = layer == SPRITE_LAYER ? drawn_x > -w && drawn_x < 256 :
        layer == PIECE_LAYER ? (drawn_x > -72 - w && drawn_x < 0) || (drawn_x + w > 256 && drawn_x < 328) :
        drawn_x > -72 && drawn_x < 328;
    fprintf(f, "E,%c,%llu,%llu,%llu,%u,%u,%02X,%u,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\n",
            " SMA"[layer], (unsigned long long)tg2v_present_frame,
            (unsigned long long)tg2v_from_picture->time.sampled, (unsigned long long)tg2v_to_picture->time.sampled,
            tg2v_phase_num, tg2v_phase_den, own->kind, own->place, own->nth, other != NULL, x, y, drawn_x, drawn_y, far_x, far_y,
            off_x, off_y, seen && drawn_y > -32 && drawn_y < 208);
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
        if (p->part >= 0)
            check(PIECE_LAYER, near, far, p->part, p->x, p->y, m->x, m->y, p->size);
        static int drawn = -1;
        if (drawn < 0) drawn = getenv("TG2_PAIR_DRAWN") != NULL;
        if (drawn && p->part >= 0 && (!i || near->pieces[i - 1].part != p->part)) {
            const ScenePart *part = &near->parts[p->part];
            fprintf(pair_log(), "D,%llu,%02X,%u,%d,%d,%d,%d\n", (unsigned long long)tg2v_present_frame,
                    part->kind, part->place, part->nth, part->x + m->x - p->x, part->y + m->y - p->y, part->first == p->part);
        }
    }
    for (unsigned i = 0; i < near->actors.count; ++i) {
        const Tg2Actor *a = &near->actors.actors[i], *m = &mixed->actors.actors[i];
        if (near->actor_part[i] >= 0)
            check(ACTOR_LAYER, near, far, near->actor_part[i], a->gx, a->gy, m->gx, m->gy, 0);
    }
}
/* The entries the VDP shows on a line, by its own rules (genesis_vdp.c): 64
 * entries, 16 sprites and 256 pixels a line unless unlimited, and a mask at
 * x = 0. */
enum { WHOLE_TABLE, LINE_LIMIT, MASK };
static uint64_t reached(const GVDP *v, int line, int limited, int *end) {
    uint64_t links = 0;
    int on_line = 0, budget = 256;
    *end = WHOLE_TABLE;
    for (Tg2Sat s = {0, 64}; s.left && s.link < 64; tg2_sat_advance(v, &s)) {
        unsigned e = tg2_sat_entry(v, s.link), size = v->vram[(e + 2) & 65535];
        int y = (int)(tg2_word(v->vram, e) & 1023) - 128;
        if (line < y || line >= y + (int)((size & 3) + 1) * 8) continue;
        if (++on_line > 16 && limited) { *end = LINE_LIMIT; break; }
        if (!(tg2_word(v->vram, e + 6) & 1023) && on_line > 1) { *end = MASK; break; }
        links |= (uint64_t)1 << s.link;
        budget -= (int)(((size >> 2) & 3) + 1) * 8;
        if (budget <= 0 && limited) { *end = LINE_LIMIT; break; }
    }
    return links;
}
static int shows(const GVDP *v, uint64_t links, const Piece *p) {
    for (int link = 0; link < 64; ++link) {
        unsigned e = tg2_sat_entry(v, link);
        if (links >> link & 1 && (int)(tg2_word(v->vram, e + 6) & 1023) - 128 == p->x &&
            (int)(tg2_word(v->vram, e) & 1023) - 128 == p->y && tg2_word(v->vram, e + 4) == p->attr &&
            (v->vram[(e + 2) & 65535] & 15u) == p->size) return 1;
    }
    return 0;
}
/* Two objects can put the same sprite at the same place: go by the entry. */
static int listed(const Scene *s, uint64_t links, const Piece *p) {
    for (int k = 0; k < 64; ++k)
        if (links >> k & 1 && s->sat_piece[k] == (int)(p - s->pieces)) return 1;
    return 0;
}
/* The same sprite of the same part in the other real picture. The next size of
 * an object can use the same tiles. */
static const Piece *same_piece(const Scene *near, const Scene *far, const Piece *p) {
    const ScenePart *own = &near->parts[p->part];
    for (unsigned j = 0; j < far->count; ++j) {
        const Piece *q = &far->pieces[j];
        if (q->part < 0 || q->attr != p->attr || q->size != p->size) continue;
        const ScenePart *part = &far->parts[q->part];
        if (tg2v_same_object(part, own) && part->record == own->record && part->nth == own->nth &&
            q->x - part->x == p->x - own->x && q->y - part->y == p->y - own->y) return q;
    }
    return NULL;
}
/* Rows 8..207 are the race picture. A vector is painted whole at N x. */
static void check_display(const GVDP *row, int line, const Picture *near_picture, const Picture *far_picture, const Scene *mixed) {
    static uint64_t real[2][PRESENT_ROWS];
    static struct { unsigned char lines, end, beside; } lost[MAX_PIECES];
    const Scene *near = &near_picture->scene;
    const GVDP *top[2] = {&near_picture->row[0], &far_picture->row[0]};
    int end;
    if (line == 8) {
        /* Every row of a picture has the same sprite table (R). */
        for (int k = 0; k < 2; ++k)
            for (int y = 0; y < PRESENT_ROWS; ++y) real[k][y] = reached(top[k], y, 1, &end);
        memset(lost, 0, sizeof lost);
    }
    if (line < 8 || line > 207) return;
    uint64_t links = reached(row, line, !gvdp_unlimited_sprites(), &end);
    for (unsigned i = 0; i < near->count; ++i) {
        const Piece *p = &near->pieces[i], *m = &mixed->pieces[i];
        int h = (int)((p->size & 3) + 1) * 8, dy = line - m->y, y = p->y + dy;
        if (dy >= 0 && dy < h && y >= 0 && y < PRESENT_ROWS && !tg2_actors_promoted(p->actor) &&
            tg2v_row_in_native(row, m, m->x, dy) && !shows(row, links, m)) {
            int beside = !tg2v_row_in_native(row, p, p->x, dy), expected = beside;
            /* Cars pair sprites and pieces on their own: only the edge. */
            if (p->part >= 0 && (beside || listed(near, real[0][y], p))) {
                const Piece *q = same_piece(near, &far_picture->scene, p);
                expected = q ? !tg2v_row_in_native(row, q, q->x, dy) || (q->y + dy >= 0 && q->y + dy < PRESENT_ROWS &&
                                                            listed(&far_picture->scene, real[1][q->y + dy], q)) : beside;
            }
            if (expected) { ++lost[i].lines; lost[i].end = (unsigned char)end; lost[i].beside |= beside; }
        }
        if (line == 207 && lost[i].lines)
            fprintf(pair_log(), "H,%llu,%02X,%d,%d,%d,%d,%d,%d,%s\n", (unsigned long long)tg2v_present_frame,
                    p->part >= 0 ? p->kind : 0, p->part >= 0 ? (int)near->parts[p->part].place : -1, p->x, m->x, m->y,
                    lost[i].beside, lost[i].lines,
                    lost[i].end == MASK ? "mask" : lost[i].end == LINE_LIMIT ? "line limit" : "table");
    }
}
void tg2v_pairs_sprites(const GVDP *row, int line, int nearer_b) {
    if (!synthesized()) return;
    check_display(row, line, nearer_b ? tg2v_to_picture : tg2v_from_picture,
                  nearer_b ? tg2v_from_picture : tg2v_to_picture, tg2v_mixed_scene());
    if (line != 100) return;
    const Scene *near = nearer_b ? &tg2v_to_picture->scene : &tg2v_from_picture->scene;
    const Scene *far = nearer_b ? &tg2v_from_picture->scene : &tg2v_to_picture->scene;
    for (Tg2Sat s = {0, 64}; s.left && s.link < 64; tg2_sat_advance(row, &s)) {
        int piece = near->count ? near->sat_piece[s.link] : -1;
        if (piece < 0 || near->pieces[piece].part < 0) continue;
        const Piece *p = &near->pieces[piece];
        unsigned e = tg2_sat_entry(row, s.link);
        check(SPRITE_LAYER, near, far, p->part, p->x, p->y,
              (int)(tg2_word(row->vram, e + 6) & 511) - 128, (int)(tg2_word(row->vram, e) & 1023) - 128, p->size);
    }
    FILE *f = pair_log();
    fprintf(f, "P,%llu,%llu,%llu,%u,%u", (unsigned long long)tg2v_present_frame,
            (unsigned long long)tg2v_from_picture->time.sampled, (unsigned long long)tg2v_to_picture->time.sampled,
            tg2v_phase_num, tg2v_phase_den);
    for (int i = SPRITE_LAYER; i < 4; ++i)
        fprintf(f, ",%u,%u,%u,%u", layer_total[i].checked, layer_total[i].off,
                layer_total[i].moved, layer_total[i].held);
    fputc('\n', f);
}
static void put_cars(FILE *f, unsigned at, unsigned size) {
    for (unsigned i = 0, n = tg2_word(g_ram, 0x217E) + 1u; i < n && i < 32; ++i)
        fprintf(f, ",%u", tg2_mem32(0xFF0000u + at + i * size));
    fputc('\n', f);
}
void tg2v_pairs_vint(void) {
    FILE *f = pair_log();
    if (!f) return;
    fprintf(f, "V,%llu,%d,%u,%d", (unsigned long long)tg2v_present_frame, tg2_frame_overdue(),
            tg2_mem32(0xFF18CA), (int16_t)tg2_word(g_ram, 0x18DE));
    put_cars(f, 0x053C, 12);
}
void tg2v_pairs_built(const Scene *s) {
    FILE *f = pair_log();
    if (!f) return;
    fprintf(f, "S,%u,%llu,%llu,%u,%d", s->serial, (unsigned long long)s->time.sampled, (unsigned long long)tg2v_present_frame,
            tg2_mem32(0xFF1946), (int16_t)tg2_word(g_ram, 0x1950));
    put_cars(f, 0x0478, 8);
}
void tg2v_pairs_time(void) {
    FILE *f = pair_log();
    if (!f) return;
    fprintf(f, "T,%llu,%u,%u,%u,%u\n", (unsigned long long)tg2v_present_frame, tg2v_from_picture->scene.serial,
            tg2v_to_picture->scene.serial, tg2v_phase_num, tg2v_phase_den);
}
/* `row` is the scroll of this row in the nearer picture itself. */
void tg2v_pairs_sky(int line, const Picture *from, const Picture *to, unsigned num, unsigned den, unsigned row, unsigned drawn) {
    static uint64_t done;
    FILE *f = pair_log();
    if (!f || done == tg2v_present_frame) return;
    done = tg2v_present_frame;
    const Picture *near = tg2v_phase_num * 2 >= tg2v_phase_den ? tg2v_to_picture : tg2v_from_picture;
    fprintf(f, "K,%llu,%d,%u,%u,%u,%u,%u,%u,%u,%u\n", (unsigned long long)tg2v_present_frame, line, from->scene.serial,
            to->scene.serial, num, den, from->time.sky, to->time.sky, drawn & 511, near->time.sky != (row & 511));
}
/* TG2_PICTURE_LOG=path: every race frame at 1x, so that a run at N x can be
 * compared with a run at 1x, for tools/check_race60_highres.py. Per native
 * pixel: the mean colour of its N x N output pixels, and how far
 * apart the output pixels are (0 for native art). */
void tg2v_pairs_finished(const uint32_t *pixels, int stride, int width, int scale) {
    static FILE *file;
    static int checked;
    static unsigned char row[4096 * 4];
    FILE *f = pair_log();
    int synthesized_from = tg2v_from_picture ? (int)tg2v_from_picture->time.sampled : 0;
    if (!checked) {
        const char *path = getenv("TG2_PICTURE_LOG");
        checked = 1;
        if (path && *path) file = fopen(path, "wb");
    }
    if (!pixels || !tg2v_last_frame_race || tg2_frame_overdue()) return;
    if (f) {
        char json[1024];
        tg2_effects_json(json, sizeof json);
        fprintf(f, "N,%llu,%u,%u", (unsigned long long)tg2v_present_frame, synthesized_from ? tg2v_phase_num : 0,
                synthesized_from ? tg2v_phase_den : 0);
        tg2_actors_log(f);
        fprintf(f, ",{%s,", json);
        tg2_hud_json(json, sizeof json);
        fprintf(f, "%s}\n", json);
    }
    if (!file || width / scale > 4096) return;
    unsigned head[] = {0x31434950u, (unsigned)tg2v_present_frame, (unsigned)(width / scale), PRESENT_ROWS,
                       synthesized_from ? tg2v_phase_num : 0, synthesized_from ? tg2v_phase_den : 0};
    fwrite(head, sizeof head, 1, file);
    for (int y = 0; y < PRESENT_ROWS; ++y) {
        for (int x = 0; x < width / scale; ++x) {
            const uint32_t *box = pixels + (size_t)y * scale * stride + x * scale;
            unsigned far = 0;
            for (int ch = 0; ch < 3; ++ch) {
                unsigned sum = 0, low = 255, high = 0;
                for (int k = 0; k < scale * scale; ++k) {
                    unsigned c = (box[(size_t)(k / scale) * stride + k % scale] >> (16 - ch * 8)) & 255;
                    sum += c;
                    if (c < low) low = c;
                    if (c > high) high = c;
                }
                row[x * 4 + ch] = (unsigned char)((sum + (unsigned)(scale * scale) / 2) / (unsigned)(scale * scale));
                if (high - low > far) far = high - low;
            }
            row[x * 4 + 3] = (unsigned char)far;
        }
        fwrite(row, 4, (size_t)(width / scale), file);
    }
}
#endif
