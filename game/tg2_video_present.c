/* Interpolate race pictures and compose the final presentation. */
#include "tg2_video_internal.h"

/* Completed pictures are immutable host snapshots. The guest still executes
 * every instruction, IRQ and DMA with the stock budget. A picture stands for the
 * V-int at which the game copied its positions, and a fixed delay covers the
 * measured 2/3-V-int build time without extrapolation.
 * Full per-row VDP copies also preserve mid-frame raster and palette changes.
 * They are never passed to the bus, scheduler or serialized machine state. */


/* Atlas palette nibbles: border 6, asphalt/lane 14/13, or 13/12 when the
 * verge is 14 (tg2_road_asphalt, tg2_highres.h). Banks 0/1 and the four row
 * ranges encode discrete stripe/ground phases. Measure the authored
 * silhouette instead of interpolating atlas addresses. */
static RoadGeometry road_geometry(const GVDP *v, int line) {
    RoadGeometry result = {256, -257, 0};
    unsigned py = (line + v->vsram[1]) & 511;
    if (py >= 432) return result; /* ground separator/panorama, not a road template */
    unsigned base = (v->reg[4] & 7) << 13;
    unsigned attr;
    unsigned asphalt = tg2_road_asphalt(tg2v_pixel(v, base, -256, py, &attr) & 15);
    for (int x = -256; x < 256; ++x) {
        unsigned nib = tg2v_pixel(v, base, x, py, &attr) & 15;
        if (tg2_road_nibble(nib, asphalt)) {
            if (x < result.left) result.left = x;
            result.right = x;
            result.valid = 1;
        }
    }
    return result;
}

static Picture *tg2v_pictures;
static unsigned picture_index, picture_key;
static PictureTime picture_time; /* of the picture the game shows */
static int picture_due, capture_picture;
Picture *tg2v_from_picture, *tg2v_to_picture;
unsigned tg2v_phase_num, tg2v_phase_den;
/* The skyline of this frame, between its own two pictures. */
static struct { const Picture *from, *to; unsigned num, den, scroll; } sky;
static Scene mixed_scene;
#ifdef GEN_ENABLE_TRACE
const Scene *tg2v_mixed_scene(void) { return &mixed_scene; }
#endif
/* Optional read-only qualification stream. Each row owns three complete
 * plane-B index strips: the two real endpoints and the actual presented row,
 * plus (TG2ROAD2) the nearer endpoint's row at the presented atlas row with
 * its own H-scroll: the authored row a re-taken stripe phase selects (task
 * 45), so the checker can prove the image is that row, translated.
 * Export before sprites/HUD so occlusion cannot hide broken road topology. */
#ifdef GEN_ENABLE_TRACE
static FILE *road_audit;
static void audit_u32(unsigned value) {
    unsigned char bytes[4] = {value, value >> 8, value >> 16, value >> 24};
    fwrite(bytes, 1, sizeof bytes, road_audit);
}
static void audit_begin(void) {
    const char *dir = getenv("TG2_ROAD_AUDIT_DIR");
    if (!dir || !*dir || !tg2v_from_picture) return;
    char path[1024];
    snprintf(path, sizeof path, "%s/frame-%06llu.road", dir,
             (unsigned long long)tg2v_present_frame);
    road_audit = fopen(path, "wb");
    if (!road_audit) { perror(path); exit(1); }
    fwrite("TG2ROAD2", 1, 8, road_audit);
    unsigned header[] = {(unsigned)tg2v_present_frame, (unsigned)tg2v_from_picture->time.sampled,
        (unsigned)tg2v_to_picture->time.sampled, tg2v_phase_num, tg2v_phase_den, (unsigned)-384,
        1024, 140, 73};
    for (unsigned i = 0; i < sizeof header / sizeof *header; ++i) audit_u32(header[i]);
}
static void audit_row(int line, const GVDP *a, const GVDP *b, const GVDP *image,
                      int image_hs, unsigned image_vsram) {
    if (!road_audit || line < 140 || line > 212) return;
    /* The presented strip keeps the translated H-scroll explicitly: the row's
     * endpoint snapshots are restored before this export, so the image must
     * not be read back from the (now original) snapshot. Sprites never reach
     * this plane-B-only export. */
    const GVDP *sources[] = {a, b, image, image};
    for (int i = 0; i < 4; ++i) {
        const GVDP *v = sources[i];
        unsigned py = (line + (i >= 2 ? image_vsram : v->vsram[1])) & 511;
        unsigned hs = i == 2 ? (unsigned)image_hs : tg2v_hscroll(v, line, 1);
        unsigned base = (v->reg[4] & 7) << 13;
        audit_u32(py);
        audit_u32(hs);
        unsigned char row[1024];
        for (int x = 0; x < 1024; ++x) {
            unsigned attr;
            row[x] = tg2v_pixel(v, base, tg2v_road_x(x - 384, hs, py), py, &attr);
        }
        if (fwrite(row, 1, sizeof row, road_audit) != sizeof row) {
            perror("road audit write"); exit(1);
        }
    }
}
#endif
void tg2v_presentation_clear(void) {
    if (tg2v_pictures)
        for (int i = 0; i < PRESENT_HISTORY; ++i) tg2v_pictures[i].valid = 0;
    picture_due = capture_picture = 0;
    tg2v_from_picture = tg2v_to_picture = NULL;
    sky.from = sky.to = NULL;
    picture_key = 0;
}
void tg2_video_frame(uint64_t frame, int on) {
#ifdef GEN_ENABLE_TRACE
    if (road_audit) { fclose(road_audit); road_audit = NULL; }
#endif
    if (on != tg2v_race60 || frame < tg2v_present_frame) tg2v_presentation_clear();
    tg2v_race60 = on;
    tg2v_present_frame = frame;
    tg2_actors_frame(frame);
    /* No row producer runs, so no picture will raise the N x canvas. */
    if (!tg2v_renderer_enabled()) tg2v_highres_wanted = 0;
}
static int mix_reverse;
/* The real picture that a synthesized one takes its content from. */
const Scene *tg2v_nearer_scene(void) {
    return tg2v_phase_num * 2 >= tg2v_phase_den ? &tg2v_to_picture->scene : &tg2v_from_picture->scene;
}
/* Undo log for the per-row VDP edit (see scanline()). The presented row is
 * produced by patching the endpoint's own private snapshot and restoring it,
 * instead of copying the whole 64 KiB GVDP for every presented scanline. */
static unsigned sprite_undo_addr[64], sprite_undo_x[64], sprite_undo_y[64];
static unsigned sprite_undo_count;
static int mix(int a, int b) {
    unsigned num = mix_reverse ? tg2v_phase_den - tg2v_phase_num : tg2v_phase_num;
    return a + (int)lround((double)(b - a) * num / tg2v_phase_den);
}
static unsigned mix_wrap(unsigned a, unsigned b, unsigned mask) {
    int delta = (int)((b - a + (mask + 1) / 2) & mask) - (int)((mask + 1) / 2);
    return mix((int)a, (int)a + delta) & mask;
}
static void put_word(unsigned char *p, unsigned a, unsigned x) {
    p[a & 65535] = x >> 8;
    p[(a + 1) & 65535] = x;
}
/* How far each part of the nearer picture has moved. An object is
 * found in the other picture by its place on the track, never by its tiles:
 * in a row of equal trees, one reaches the size the next has just left. A
 * part keeps its own counterpart (a pole's head rises over its shaft); when
 * the object changed size, all of it follows its foot. An object that is
 * not in the other picture stays where the nearer one has it. */
static struct { short x, y, partner; } part_shift[MAX_PARTS];   /* partner: the same part at any size, or -1 */
static void mix_parts(const Scene *a, const Scene *b) {
    for (unsigned i = 0; i < a->part_count; ++i) {
        const ScenePart *from = &a->parts[i], *to = NULL, *anchor = NULL;
        part_shift[i].partner = -1;
        for (unsigned j = 0; j < b->part_count && !to; ++j) {
            const ScenePart *q = &b->parts[j];
            if (!tg2v_same_object(q, from)) continue;
            if (tg2v_same_foot(from, b->parts, (int)j)) anchor = q;
            if (q->record != from->record || q->nth != from->nth) continue;
            part_shift[i].partner = (short)j;
            if (q->model == from->model) to = q;
        }
        if (!to) { from = &a->parts[from->foot]; to = anchor; }
        part_shift[i].x = (short)(to ? mix(from->x, to->x) - from->x : 0);
        part_shift[i].y = (short)(to ? mix(from->y, to->y) - from->y : 0);
    }
}
static int sprite_part(const Scene *scene, int link) {
    int piece = scene->count ? scene->sat_piece[link] : -1;
    return piece < 0 ? -1 : scene->pieces[piece].part;
}
static void move_sprite(GVDP *out, unsigned entry, unsigned x, unsigned y) {
    if (sprite_undo_count < 64) {
        sprite_undo_addr[sprite_undo_count] = entry;
        sprite_undo_y[sprite_undo_count] = tg2_word(out->vram, entry);
        sprite_undo_x[sprite_undo_count] = tg2_word(out->vram, entry + 6);
        ++sprite_undo_count;
    }
    put_word(out->vram, entry, y);
    put_word(out->vram, entry + 6, x);
}
/* Scenery and rivals move with their object. Every other sprite (the player's
 * car, HUD, messages, flames, dust) is matched by tile/size and nearest screen
 * position, never by the SAT allocation index (the game builds that list backwards and culls
 * entries). Appearance/disappearance and animation changes keep the older
 * picture. `near` and `far` are the scenes of `out` and `b`. */
static void mix_sprites(GVDP *out, const GVDP *b, const Scene *near, const Scene *far) {
    unsigned char used[80] = {0};
    for (Tg2Sat ia = {0, 64}; ia.left && ia.link < 64; tg2_sat_advance(out, &ia)) {
        unsigned a = tg2_sat_entry(out, ia.link);
        int ax = (tg2_word(out->vram, a + 6) & 511), ay = tg2_word(out->vram, a) & 1023;
        int part = sprite_part(near, ia.link);
        if (part >= 0) {
            move_sprite(out, a, (unsigned)(ax + part_shift[part].x) & 511,
                        (unsigned)(ay + part_shift[part].y) & 1023);
            continue;
        }
        int best = -1, distance = 96;
        for (Tg2Sat ib = {0, 64}; ib.left && ib.link < 64; tg2_sat_advance(b, &ib)) {
            unsigned q = tg2_sat_entry(b, ib.link);
            if (!used[ib.link] && tg2_word(out->vram, a + 4) == tg2_word(b->vram, q + 4) &&
                out->vram[(a + 2) & 65535] == b->vram[(q + 2) & 65535] && sprite_part(far, ib.link) < 0) {
                int d = abs(ax - (int)(tg2_word(b->vram, q + 6) & 511)) +
                        abs(ay - (int)(tg2_word(b->vram, q) & 1023));
                if (d < distance) { best = ib.link; distance = d; }
            }
        }
        if (best < 0) continue;
        used[best] = 1;
        unsigned q = tg2_sat_entry(b, best);
        move_sprite(out, a, mix_wrap(ax, tg2_word(b->vram, q + 6) & 511, 511),
                    mix_wrap(ay, tg2_word(b->vram, q) & 1023, 1023));
    }
}
/* The rows of each sprite that a real picture displays, by table entry: the VDP
 * stops a line at 16 sprites or 256 pixels, or at a sprite at x = 0, with which
 * the game hides what stands behind a crest. The nearer picture decides for the
 * synthesized one, or a foot or a whole line of an object would come and go
 * with the rounding of the positions in between. */
static uint32_t shown_rows[2][64];                              /* nearer, other */
static void note_shown_rows(const GVDP *v, uint32_t *rows) {
    static struct { unsigned char sprites, cells, full; } lines[1024 + 32];
    int limited = !gvdp_unlimited_sprites();
    memset(lines, 0, sizeof lines);
    memset(rows, 0, sizeof shown_rows[0]);
    for (Tg2Sat s = {0, 64}; s.left && s.link < 64; tg2_sat_advance(v, &s)) {
        unsigned e = tg2_sat_entry(v, s.link), size = v->vram[(e + 2) & 65535];
        unsigned y = tg2_word(v->vram, e) & 1023;
        for (unsigned r = 0; r < ((size & 3) + 1) * 8; ++r) {
            if (lines[y + r].full) continue;
            ++lines[y + r].sprites;
            if ((limited && lines[y + r].sprites > 16) ||
                (lines[y + r].sprites > 1 && !(tg2_word(v->vram, e + 6) & 1023))) { lines[y + r].full = 1; continue; }
            rows[s.link] |= (uint32_t)1 << r;
            lines[y + r].cells += (unsigned char)(((size >> 2) & 3) + 1);
            if (limited && lines[y + r].cells >= 32) lines[y + r].full = 1;
        }
    }
}
static struct { unsigned entry, y; } hidden[64];
static unsigned hidden_count;
/* Take the other sprites off this line. Returns 1 when what stays is more than
 * the VDP draws on one: sprites meet on a line that they do not share in the
 * real picture. */
static int show_rows(GVDP *out, int line) {
    unsigned sprites = 0, cells = 0;
    hidden_count = 0;
    for (Tg2Sat s = {0, 64}; s.left && s.link < 64; tg2_sat_advance(out, &s)) {
        unsigned e = tg2_sat_entry(out, s.link), size = out->vram[(e + 2) & 65535], y = tg2_word(out->vram, e);
        unsigned row = (unsigned)line + 128 - (y & 1023);
        if (row >= ((size & 3) + 1) * 8) continue;
        if (shown_rows[0][s.link] >> row & 1 && tg2_word(out->vram, e + 6) & 1023) {
            ++sprites;
            cells += ((size >> 2) & 3) + 1;
        } else {
            hidden[hidden_count].entry = e;
            hidden[hidden_count++].y = y;
            put_word(out->vram, e, 0);
        }
    }
    return sprites > 16 || cells > 32;
}
/* The game leaves objects and cars beside the native picture out of its sprite
 * table (Piece.beside). What moves into it on the way to the other picture gets a
 * free entry, behind the nearer objects as the game links them. */
enum { MAX_ENTERING = 16 };
static struct { int piece, link, after; } entering[MAX_ENTERING];
static unsigned entering_count;
static int in_native(const Piece *p) {
    int width = (int)(((p->size >> 2) & 3) + 1) * 8;
    return p->x < 256 && p->x + width > 0;
}
int tg2v_row_in_native(const GVDP *v, const Piece *p, int x, int y) {
    int w = (int)(((p->size >> 2) & 3) + 1) * 8, h = (int)((p->size & 3) + 1) * 8;
    for (int i = x < 0 ? -x : 0; i < w && x + i < 256; ++i)
        if (tg2_sprite_texel(v, p->attr, i, y, w, h)) return 1;
    return 0;
}
/* The rows that the other picture displays of the same sprite. */
static uint32_t other_rows(const Scene *a, const Piece *p, const Scene *b, uint32_t unknown) {
    if (p->part < 0) return unknown;
    const ScenePart *own = &a->parts[p->part];
    int partner = part_shift[p->part].partner;
    for (int k = 0; partner >= 0 && k < 64; ++k) {
        const Piece *q = b->sat_piece[k] < 0 ? NULL : &b->pieces[b->sat_piece[k]];
        if (q && q->part == partner && q->attr == p->attr && q->size == p->size &&
            q->x - b->parts[partner].x == p->x - own->x && q->y - b->parts[partner].y == p->y - own->y)
            return shown_rows[1][k];
    }
    return unknown;
}
/* A listed sprite on the native edge can have rows without a pixel inside it.
 * What the nearer picture does with those cannot be seen: ask the other one. */
static void complete_rows(const Scene *a, const Scene *b, const GVDP *v) {
    for (int k = 0; k < 64 && a->count; ++k) {
        const Piece *p = a->sat_piece[k] < 0 ? NULL : &a->pieces[a->sat_piece[k]];
        if (!p || (p->x >= 0 && p->x + (int)(((p->size >> 2) & 3) + 1) * 8 <= 256)) continue;
        uint32_t rows = other_rows(a, p, b, 0) & ~shown_rows[0][k];
        for (int y = 0; y < (int)((p->size & 3) + 1) * 8; ++y)
            if (rows >> y & 1 && !tg2v_row_in_native(v, p, p->x, y)) shown_rows[0][k] |= (uint32_t)1 << y;
    }
}
static void enter_sprites(const Scene *a, const Scene *b) {
    int entries = (int)a->sat_size / 8;
    for (int i = 0; i < (int)a->count && entries && entries + (int)entering_count < 64; ++i) {
        if (!a->pieces[i].beside || !in_native(&mixed_scene.pieces[i])) continue;
        if (entering_count == MAX_ENTERING) break;
        int after = -1, farther = entries;
        for (int k = 0; k < entries; ++k) {
            if (a->sat_piece[k] > i) after = k;
            else if (a->sat_piece[k] >= 0 && farther == entries) farther = k;
        }
        if (after < 0) after = farther - 1;
        if (after < 0) continue;
        int link = entries + (int)entering_count;
        entering[entering_count].piece = i;
        entering[entering_count].link = link;
        entering[entering_count++].after = after;
        mixed_scene.sat_piece[link] = (short)i;
        shown_rows[0][link] = other_rows(a, &a->pieces[i], b, ~(uint32_t)0);
    }
}
static unsigned char entering_undo[MAX_ENTERING][9];
static void link_entering(GVDP *out) {
    for (unsigned i = 0; i < entering_count; ++i) {
        const Piece *p = &mixed_scene.pieces[entering[i].piece];
        unsigned char *e = &out->vram[tg2_sat_entry(out, entering[i].link)];
        unsigned char *before = &out->vram[tg2_sat_entry(out, entering[i].after) + 3];
        memcpy(entering_undo[i], e, 8);
        entering_undo[i][8] = *before;
        put_word(e, 0, (unsigned)(p->y + 128) & 1023);
        e[2] = (unsigned char)p->size;
        e[3] = *before;
        put_word(e, 4, p->attr);
        put_word(e, 6, (unsigned)(p->x + 128) & 511);
        *before = (unsigned char)entering[i].link;
    }
}
static void unlink_entering(GVDP *out) {
    for (unsigned i = entering_count; i-- > 0;) {
        memcpy(&out->vram[tg2_sat_entry(out, entering[i].link)], entering_undo[i], 8);
        out->vram[tg2_sat_entry(out, entering[i].after) + 3] = entering_undo[i][8];
    }
}
static void mix_pieces(const Scene *a, const Scene *b) {
    mixed_scene = *a;
    if (a->banner && b->banner) {
        double t=(double)tg2v_phase_num/tg2v_phase_den; if(mix_reverse)t=1-t;
        mixed_scene.banner_left=a->banner_left+(b->banner_left-a->banner_left)*t;
        mixed_scene.banner_right=a->banner_right+(b->banner_right-a->banner_right)*t;
    }
    mix_parts(a, b);
    unsigned char actor_used[TG2_MAX_ACTORS]={0};
    for(unsigned i=0;i<a->actors.count;++i) {
        const Tg2Actor *p=&a->actors.actors[i]; int best=-1;double distance=96;
        int part=a->actor_part[i];
        for(unsigned j=0;j<b->actors.count;++j) {
            const Tg2Actor *q=&b->actors.actors[j]; int other=b->actor_part[j];
            if(part>=0 && other>=0 && tg2v_same_object(&a->parts[part],&b->parts[other])) {best=j;break;}
            if(part>=0 || other>=0 || actor_used[j] || p->record!=q->record || p->identity!=q->identity) continue;
            double d=fabs(p->x-q->x)+fabs(p->y-q->y);
            if(d<distance){best=j;distance=d;}
        }
        if(best>=0){
            actor_used[best]=1; Tg2Actor *m=&mixed_scene.actors.actors[i];
            float t=(float)tg2v_phase_num/tg2v_phase_den;if(mix_reverse)t=1-t;
            /* Its clip line is the ground it stands on, or a crest before it.
             * It moves with it: a whole pixel hides a distant car. */
            if(part>=0) m->clip=p->clip+(b->actors.actors[best].clip-p->clip)*t;
            m->x=p->x+(b->actors.actors[best].x-p->x)*t;
            m->y=p->y+(b->actors.actors[best].y-p->y)*t;
            m->continuous=p->continuous+(b->actors.actors[best].continuous-p->continuous)*t;
            m->projection=p->projection+(b->actors.actors[best].projection-p->projection)*t;
            m->depth=p->depth+(b->actors.actors[best].depth-p->depth)*t;
            m->height_scale=p->height_scale+(b->actors.actors[best].height_scale-p->height_scale)*t;
        }
    }
    unsigned char used[MAX_PIECES] = {0};
    for (unsigned i = 0; i < a->count; ++i) {
        const Piece *p = &a->pieces[i];
        if (p->part >= 0) {
            mixed_scene.pieces[i].x = p->x + part_shift[p->part].x;
            mixed_scene.pieces[i].y = p->y + part_shift[p->part].y;
            continue;
        }
        int best = -1, distance = 96;
        for (unsigned j = 0; j < b->count; ++j) {
            const Piece *q = &b->pieces[j];
            if (used[j] || q->part >= 0 || p->attr != q->attr || p->size != q->size) continue;
            int d = abs(p->x - q->x) + abs(p->y - q->y);
            if (d < distance) { best = (int)j; distance = d; }
        }
        if (best >= 0) {
            used[best] = 1;
            mixed_scene.pieces[i].x = mix(p->x, b->pieces[best].x);
            mixed_scene.pieces[i].y = mix(p->y, b->pieces[best].y);
        }
    }
    /* The 1x synthesized SAT rounds piece positions. Derive each actor's
     * integer reference from its object, which itself needs no rounding, or
     * the player's car's from those same pieces, and keep that one inside the
     * integer cell, as on native projection endpoints. */
    for(unsigned i=0;i<a->actors.count;++i) {
        const Tg2Actor *original=&a->actors.actors[i];
        Tg2Actor *actor=&mixed_scene.actors.actors[i];
        int part=a->actor_part[i];
        if(part>=0) {
            actor->gx=(short)(original->gx+part_shift[part].x);
            actor->gy=(short)(original->gy+part_shift[part].y);
            continue;
        }
        for(unsigned j=0,found=0;j<a->count && !found;++j) if(a->pieces[j].actor==(int)i) {
            const Piece *p=&a->pieces[j];
            for(unsigned k=0;k<original->guest_count;++k) {
                const Tg2ModelPiece *q=&a->actors.pieces[original->guest_first+k];
                if(p->attr==q->attr && p->size==q->size &&
                   p->x==original->gx+q->dx && p->y==original->gy+q->dy) {
                    actor->gx=mixed_scene.pieces[j].x-q->dx;
                    actor->gy=mixed_scene.pieces[j].y-q->dy;
                    found=1;break;
                }
            }
        }
        actor->x=fmax(actor->gx,fmin(actor->gx+255.0/256,actor->x));
        actor->y=fmax(actor->gy,fmin(actor->gy+255.0/256,actor->y));
    }
    entering_count = 0;
    if (tg2v_phase_num) enter_sprites(a, b);    /* the game's own picture stays as it is */
}
/* The game shows a picture by swapping its two raster lists. Watch every
 * frame, also those a late runner will not show: after two swaps the pointer
 * is back where it was, and a picture that is copied late keeps its own time.
 * One whose build was not seen (after a state load) has none and is left out:
 * the ordinary image stays until the first known one is old enough. */
static void watch_picture(void) {
    unsigned key = tg2_mem32(0xFF231E);
    if (key == picture_key) return;
    picture_key = key;
    picture_time = *tg2v_newest_time();
    picture_due = picture_time.sampled != 0;
}
static int bracket(uint64_t target, int sky_time, Picture **from, Picture **to, unsigned *num, unsigned *den) {
    uint64_t low = 0, high = 0;
    *from = *to = NULL;
    for (int i = 0; i < PRESENT_HISTORY; ++i) {
        Picture *p = &tg2v_pictures[i];
        uint64_t at = sky_time ? p->time.sky_sampled : p->time.sampled;
        if (!p->valid || !at) continue;
        if (at <= target && at > low) { *from = p; low = at; }
        if (at >= target && (!*to || at < high)) { *to = p; high = at; }
    }
    if (!*from) return 0;
    if (!*to) *to = *from;      /* a long build: hold the newest picture */
    *den = *to == *from ? 1 : (unsigned)(high - low);
    *num = *to == *from ? 0 : (unsigned)(target - low);
    return 1;
}
static void presentation_begin(const GVDP *v) {
    tg2v_from_picture = tg2v_to_picture = NULL;
    sky.from = sky.to = NULL;
    capture_picture = 0;
    if (!tg2v_pictures) tg2v_pictures = calloc(PRESENT_HISTORY, sizeof *tg2v_pictures);
    if (!tg2v_pictures) return;
    if (picture_due) {
        picture_due = 0;
        picture_index = (picture_index + 1) % PRESENT_HISTORY;
        Picture *p = &tg2v_pictures[picture_index];
        p->valid = 1;
        p->time = picture_time;
        tg2v_select_scene(v);
        if (tg2v_shown) p->scene = *tg2v_shown;
        else memset(&p->scene, 0, sizeof p->scene);
        const Tg2RoadPhase *phase = tg2_road_phase_for(picture_key);
        if (phase) p->phase = *phase;
        else p->phase.valid = 0;
        capture_picture = 1;
#ifdef GEN_ENABLE_TRACE
        tg2v_pairs_capture(v, p, tg2v_scene_history());
#endif
    }
    if (tg2v_present_frame < SKY_DELAY) return;
    if (!bracket(tg2v_present_frame - PRESENT_DELAY, 0, &tg2v_from_picture, &tg2v_to_picture, &tg2v_phase_num, &tg2v_phase_den))
        return;                 /* warm-up: original image until bracketed */
    Picture *from, *to;
    if (bracket(tg2v_present_frame - SKY_DELAY, 1, &from, &to, &sky.num, &sky.den)) {
        sky.from = from; sky.to = to;
        int delta = (int)((to->time.sky - from->time.sky + 256) & 511) - 256;
        sky.scroll = (from->time.sky + (unsigned)(int)lround((double)delta * sky.num / sky.den)) & 511;
    }
    mix_reverse = tg2v_phase_num * 2 >= tg2v_phase_den;
    /* Line 0 of a picture that is being copied is still to come. */
    const Picture *ends[2] = {mix_reverse ? tg2v_to_picture : tg2v_from_picture,
                              mix_reverse ? tg2v_from_picture : tg2v_to_picture};
    const GVDP *top[2];
    for (int i = 0; i < 2; ++i) {
        top[i] = capture_picture && ends[i] == &tg2v_pictures[picture_index] ? v : &ends[i]->row[0];
        note_shown_rows(top[i], shown_rows[i]);
    }
    mix_pieces(&ends[0]->scene, &ends[1]->scene);
    complete_rows(&ends[0]->scene, &ends[1]->scene, top[0]);
    mix_reverse = 0;
#ifdef GEN_ENABLE_TRACE
    tg2v_pairs_time();
    tg2v_pairs_pieces(&mixed_scene, tg2v_phase_num * 2 >= tg2v_phase_den);
    audit_begin();
#endif
}
/* Rows whose phase was re-taken, and pair changes left at the nearest
 * picture's choice because they would change the row's width (template
 * 1/2 <-> 3/4). Exposed through `tg2_video` for the evidence tools. */
unsigned long long tg2v_phase_rows, tg2v_phase_family_kept;
static void road_phase_row(GVDP *row, int line, int nearer_b) {
    const Tg2RoadPhase *pa = &tg2v_from_picture->phase, *pb = &tg2v_to_picture->phase;
    const Tg2RoadPhase *ps = nearer_b ? pb : pa;
    if (!pa->valid || !pb->valid || !tg2v_phase_num || tg2v_phase_num >= tg2v_phase_den)
        return;
    int32_t delta = (int32_t)(pb->view - pa->view);
    if (delta <= -0x40000 || delta >= 0x40000)         /* lap wrap, reset */
        return;
    uint32_t view = pa->view + (uint32_t)(int32_t)((int64_t)delta * tg2v_phase_num /
                                                    tg2v_phase_den);
    int i = line - TG2_ROAD_PHASE_TOP;               /* emitter line */
    int own = tg2_road_phase_class(ps, ps->view, i);
    int now = tg2_road_phase_class(ps, view, i);
    if (!own || !now || own == now)
        return;
    /* Only a row the emitter rule reproduces is re-phased (99.4 % of road
     * lines on Cologne; the rest keep the nearest picture's row). */
    if ((row->vsram[1] & 0x3FF) != (tg2_road_phase_vsram(ps, i, own) & 0x3FF))
        return;
    if ((own <= 2) != (now <= 2)) { ++tg2v_phase_family_kept; return; }
    row->vsram[1] = (uint16_t)(tg2_road_phase_vsram(ps, i, now) & 0x3FF);
    ++tg2v_phase_rows;
}
static const GVDP *other_endpoint_row(int line) {
    const Picture *p = tg2v_phase_num * 2 >= tg2v_phase_den ? tg2v_from_picture : tg2v_to_picture;
    return p && line >= 0 && line < PRESENT_ROWS ? &p->row[line] : NULL;
}
void tg2v_blend_effects(void) {
    int nearer_b = tg2v_phase_num * 2 >= tg2v_phase_den;
    const Picture *other = nearer_b ? tg2v_from_picture : tg2v_to_picture;
    double t = (double)tg2v_phase_num / tg2v_phase_den;
    if (other && !other->scene.banner)
        tg2_effects_blend(other_endpoint_row, &other->scene.tunnel, nearer_b ? 1 - t : t);
}
void tg2v_scanline(const GVDP *v, int line, const uint32_t *native, int nw,
                     uint32_t *out, int w) {
    if (!line) {
        capture_picture = 0;
        tg2v_from_picture = tg2v_to_picture = NULL;
        /* An overdue frame is not presented: skip the whole synthesis so the
         * guest tick can be repaid sooner. Guest rendering is unaffected. */
        if (tg2v_race60 && nw == 256 && tg2_race_picture(v)) {
            watch_picture();
#ifdef GEN_ENABLE_TRACE
            tg2v_pairs_vint();
#endif
            if (!tg2_frame_overdue()) presentation_begin(v);
        }
    }
    /* Capture every row of an eligible picture, including transient raster
     * bands that use the original row producer below. */
    if (capture_picture && tg2v_pictures && line < PRESENT_ROWS) {
        tg2v_pictures[picture_index].row[line] = *v;
        tg2v_pictures[picture_index].road[line] = road_geometry(v, line);
#ifdef GEN_ENABLE_TRACE
        tg2v_pairs_row(&tg2v_pictures[picture_index], line);
#endif
    }
    if (!tg2v_race60 || line >= PRESENT_ROWS || nw != 256 || !tg2_race_picture(v) || !tg2v_from_picture ||
        tg2_frame_overdue()) {
        tg2v_draw_scanline(v, line, native, nw, out, w);
        return;
    }
    const GVDP *a = &tg2v_from_picture->row[line], *b = &tg2v_to_picture->row[line];
    int nearer_b = tg2v_phase_num * 2 >= tg2v_phase_den;
    const GVDP *source = nearer_b ? b : a;
    /* The snapshot is host-only, immutable between captures and never read by
     * the guest, so the row can be rendered from it directly after applying
     * the two edits below. Copying the complete VDP state per presented
     * scanline cost ~66 KiB x 224 = 14.8 MiB of memory traffic every frame at
     * 60 fps (and evicted the very VRAM the renderer then reads); the undo
     * log is at most 64 sprite entries plus one scroll word. */
    GVDP *row_vdp = (GVDP *)source;
    /* Task 45: the stripe phase is the row's choice between the two members
     * of an authored template pair (identical art and width, other palette
     * bank). Re-take that choice at the interpolated view position with the
     * game's own emitter rule, so lane marks and ground bands advance every
     * V-int; geometry, art, palette and VRAM stay the nearest picture's. */
    unsigned vsram_saved = row_vdp->vsram[1];
    road_phase_row(row_vdp, line, nearer_b);
    /* VSRAM selects a row in one of four authored road atlases, carrying
     * width, stripe phase, palette bank and ground type together. Keep that
     * entire discrete row, VRAM, CRAM and register state from ONE endpoint.
     * Only translate its geometry horizontally; never interpolate atlas Y. */
    unsigned hs = mix_wrap(tg2v_hscroll(a, line, 1), tg2v_hscroll(b, line, 1), 511);
    RoadGeometry ga = tg2v_from_picture->road[line], gb = tg2v_to_picture->road[line];
    /* Ground/separator rows (atlas Y 432..447) have an opaque half and a
     * transparent half. Both endpoints can be non-road there, so the road
     * envelope below does not constrain the interpolated scroll. Translating
     * such a row can move the transparent half onto the native edge and leave
     * a one-line black gap (visible only on synthesized pictures). Keep the
     * row's own discrete scroll instead, exactly like its atlas Y, VRAM and
     * palette. The skyline (rows 449..511) has a scroll and a time of its own. */
    unsigned source_py = (line + source->vsram[1]) & 511;
    if (source_py > 448 && sky.from)
        hs = sky.scroll;
    else if (!(ga.valid && gb.valid) && !(ga.valid != gb.valid) &&
        source_py >= 432 && source_py < 448)
        hs = tg2v_hscroll(source, line, 1);
    else if (ga.valid && gb.valid) {
        RoadGeometry shape = nearer_b ? gb : ga;
        int ca = 128 + ((tg2v_hscroll(a, line, 1) + 128) & 511) - 256;
        int cb = 128 + ((tg2v_hscroll(b, line, 1) + 128) & 511) - 256;
        int center = 128 + ((hs + 128) & 511) - 256;
        int la = ca + ga.left, lb = cb + gb.left;
        int ra = ca + ga.right, rb = cb + gb.right;
        int lo_l = (la < lb ? la : lb) - shape.left;
        int lo_r = (ra < rb ? ra : rb) - shape.right;
        int hi_l = (la > lb ? la : lb) - shape.left;
        int hi_r = (ra > rb ? ra : rb) - shape.right;
        int lower = lo_l > lo_r ? lo_l : lo_r, upper = hi_l < hi_r ? hi_l : hi_r;
        /* The selected endpoint's centre is always feasible. Clamp only the
         * translation so both edges stay in their neighbours' envelopes;
         * stripe topology and width remain an authored, unmixed road row. */
        if (center < lower) center = lower;
        if (center > upper) center = upper;
        hs = (unsigned)center & 511;
    } else if (ga.valid != gb.valid) {
        hs = tg2v_hscroll(source, line, 1); /* horizon/segment boundary: snap row */
    }
#ifdef GEN_ENABLE_TRACE
    if (source_py > 448) {
        if (sky.from) tg2v_pairs_sky(line, sky.from, sky.to, sky.num, sky.den, tg2v_hscroll(source, line, 1), hs);
        else tg2v_pairs_sky(line, tg2v_from_picture, tg2v_to_picture, tg2v_phase_num, tg2v_phase_den, tg2v_hscroll(source, line, 1), hs);
    }
#endif
    unsigned scroll_slot = tg2v_hscroll_slot(row_vdp, line, 1);
    unsigned scroll_saved = tg2_word(row_vdp->vram, scroll_slot);
    put_word(row_vdp->vram, scroll_slot, hs);
    sprite_undo_count = 0;
    mix_reverse = nearer_b;
    mix_sprites(row_vdp, nearer_b ? a : b, tg2v_nearer_scene(),
                nearer_b ? &tg2v_from_picture->scene : &tg2v_to_picture->scene);
    mix_reverse = 0;
    link_entering(row_vdp);
    int unlimited = gvdp_unlimited_sprites();
    if (tg2v_phase_num && show_rows(row_vdp, line)) gvdp_set_unlimited_sprites(1);
#ifdef GEN_ENABLE_TRACE
    tg2v_pairs_sprites(row_vdp, line, nearer_b);
#endif
    uint8_t indices[GVDP_MAX_WIDTH];
    uint32_t pixels[GVDP_MAX_WIDTH];
    static GVDPRasterRow filtered_raster;
    const GVDPRasterRow *saved_layers = tg2v_filter_layers;
    int count;
    if ((tg2_highres_scale()>1 || tg2_sky_enabled()) && gvdp_capture_presented_scanline(row_vdp, line, &filtered_raster)) {
        count = gvdp_compose_captured(&filtered_raster, indices);
        tg2v_filter_layers = &filtered_raster;
    } else {
        count = gvdp_render_scanline(row_vdp, line, indices);
        tg2v_filter_layers = NULL;
    }
    for (int x = 0; x < count; ++x)
        pixels[x] = indices[x] < 192 ? genesis_dac_cram_to_argb(
            row_vdp->cram[indices[x] & 63], indices[x] >> 6) : 0xFF000000;
    const Scene *saved = tg2v_shown;
    tg2v_shown = &mixed_scene;
    tg2v_synthesizing = 1;
    tg2v_draw_scanline(row_vdp, line, pixels, nw, out, w);
    tg2v_filter_layers = saved_layers;
    tg2v_synthesizing = 0;
    tg2v_shown = saved;
    put_word(row_vdp->vram, scroll_slot, scroll_saved);
    gvdp_set_unlimited_sprites(unlimited);
    while (hidden_count) {
        --hidden_count;
        put_word(row_vdp->vram, hidden[hidden_count].entry, hidden[hidden_count].y);
    }
    unlink_entering(row_vdp);
    for (unsigned i = 0; i < sprite_undo_count; ++i) {
        put_word(row_vdp->vram, sprite_undo_addr[i], sprite_undo_y[i]);
        put_word(row_vdp->vram, sprite_undo_addr[i] + 6, sprite_undo_x[i]);
    }
#ifdef GEN_ENABLE_TRACE
    /* Endpoint snapshots must read as real pictures in the audit export. */
    unsigned image_vsram = row_vdp->vsram[1];
#endif
    row_vdp->vsram[1] = vsram_saved;
#ifdef GEN_ENABLE_TRACE
    audit_row(line, a, b, row_vdp, (int)hs, image_vsram);
#endif
}
/* The engine calls this once per completed picture, after every
 * native row was produced and before the presented-window crop. Only a
 * qualified single-player race picture with the scale above 1 is composited
 * taller; menus, 2P split-screen and interlaced pictures (native_h 448) keep
 * the machine's own picture and height. */
static int compose_presented(uint32_t *pixels, int stride, int width,
                             int native_w, int native_h) {
    if (pixels && native_h == 224 && (!tg2v_last_frame_race || tg2_highres_scale() <= 1))
        tg2_sky_paint(pixels, stride, width, 1,
            tg2v_hide_overscan && tg2v_crop_top_rows == CROP_TOP ? CROP_TOP : 0);
    if (!pixels || native_h != 224 || !tg2v_last_frame_race)
        return 0;
    int scale = tg2_highres_scale();
    if (scale <= 1)
        return 0;
    /* A wider canvas is asked for one frame late (see canvas_scale); never
     * paint into a canvas that cannot hold the Nth picture. A native-width
     * canvas (widescreen off) is always wide enough. */
    if (width > native_w && width < native_w * scale)
        return 0;
    int crop = tg2v_get_hide_overscan() && tg2v_crop_race_ok && tg2v_crop_bottom_ok &&
               tg2v_crop_top_rows == CROP_TOP && width >= 256;
    return tg2_highres_build(tg2v_present_frame, pixels, stride, width, native_w,
                             native_h, crop ? CROP_TOP : 0,
                             crop ? native_h - CROP_BOTTOM : native_h);
}
int tg2v_compose_presented(uint32_t *pixels, int stride, int width, int native_w, int native_h) {
    int height = compose_presented(pixels, stride, width, native_w, native_h);
#ifdef GEN_ENABLE_TRACE
    if (native_h == PRESENT_ROWS) tg2v_pairs_finished(pixels, stride, width, height ? height / native_h : 1);
#endif
    return height;
}
/* Called by the runner once per completed picture, after every native row was
 * produced. Cropping is presentation-only: the bands are dropped from what is
 * shown, so screenshots, hashes and the logical canvas all use the cropped
 * height, while guest output and the margin audit keep all 224 lines. An N x
 * picture drops the same bands at its own height (8N top, 16N bottom). */
int tg2v_present_window(int native_w, int native_h, int *first, int *last) {
    int factor = native_h > 0 && native_h % 224 == 0 ? native_h / 224 : 0;
    int crop = factor > 0 && tg2v_get_hide_overscan() && tg2v_crop_race_ok &&
               tg2v_crop_bottom_ok && tg2v_crop_top_rows == CROP_TOP && native_w >= 256;
    tg2v_presented_cropped = crop;
    if (crop) {
        *first = CROP_TOP * factor;
        *last = native_h - CROP_BOTTOM * factor;
        ++tg2v_crop_frames;
    } else if (tg2v_get_hide_overscan() && tg2v_crop_race_ok) {
        /* The crop was wanted but this picture draws into a band. */
        ++tg2v_crop_withheld;
    }
    return crop;
}
