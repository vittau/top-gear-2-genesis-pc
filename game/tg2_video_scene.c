/* Match actor snapshots to the displayed sprite table. */
#include "tg2_video_internal.h"

/* Snapshots match the SAT actually displayed, rather than the CPU's next
 * scene. These hooks only read registers, RAM and ROM. */



static Scene building, history[HISTORY];
const Scene *tg2v_shown;
static int current_actor = -1, current_part = -1;
/* The object behind the projection in progress ($B314). $B04C takes the kind of
 * scenery from the track's list; a car ($AFC2) passes through with kind 0. */
static int object_open, object_first, object_lateral;
static unsigned object_place;
/* The rival being drawn ($A334) by its slot in the picture's list: the only name
 * a car has, as its record is one of three liveries. Rivals never pass each
 * other: $DA28..$DA74 keeps every slot behind the one before it. */
static int car_slot(void) {
    unsigned position = tg2_mem32(0xFF1884);
    for (int i = 0; i <= (int)tg2_word(g_ram, 0x217E) && i < 32; ++i)
        if (tg2_mem32(0xFF0478u + 8u * (unsigned)i) == position) return i;
    return -1;
}
static void object_begin(void) {
    object_first = -1;
    if (!(tg2_word(g_ram, 0x187C) & 255)) {
        int slot = tg2_word(g_ram, 0x1878) == tg2_word(g_ram, 0x17D6) || (g_cpu.A[1] & 0xFFFFFF) < 0xFF8E94 ? -1 : car_slot();
        object_open = slot >= 0;
        object_place = CAR_PLACE + (unsigned)slot;
        return;
    }
    object_open = 1;
    /* $A094..$A0AA puts the entries at camera * 16 + depth (16.16 rows),
     * always a multiple of four rows. $FF17F4 is the camera in use; it keeps
     * growing from lap to lap. */
    object_place = ((tg2_mem32(0xFF17F4) << 4) + (g_cpu.D[0] << 16) + (g_cpu.D[2] & 65535)) >> 18;
}
/* The far path of the projection ($B496..$B4D4) works in 16 bits. In a tight
 * bend the road centre saturates and the distance from it overflows, which
 * lands the object on the other side: beside the native 256 pixels, but well
 * inside a wide margin. This is how far the game's X is from the full sum. */
static int object_wrap;
static int projection_wrap(void) {
    int centre = (int16_t)tg2_word(g_ram, 0x1254 + 4 * (g_cpu.D[0] & 65535));
    int from_centre = (object_lateral - (int16_t)tg2_word(g_ram, 0x17F2)) * 4 - centre * 2;
    return (int)(((int64_t)from_centre * (int16_t)g_cpu.D[4]) >> 16) - (int16_t)g_cpu.D[1];
}
static int object_part(void) {
    if (!object_open || building.part_count == MAX_PARTS) return -1;
    int index = (int)building.part_count++;
    ScenePart *part = &building.parts[index];
    if (object_first < 0) object_first = index;
    *part = (ScenePart){.place = object_place, .record = g_cpu.A[1] & 0xFFFFFF,
        .x = (short)((int16_t)g_cpu.D[1] + 128 + object_wrap),
        .y = (short)((int16_t)g_cpu.D[2] + (int16_t)tg2_word(g_ram, 0x2452) - 128),
        .first = (short)object_first, .lateral = (short)object_lateral, .kind = tg2_word(g_ram, 0x187C) & 255,
        .model = g_cpu.D[7] & 255};
    for (int i = object_first; i < index; ++i) part->nth += building.parts[i].record == part->record;
    part->foot = (short)(part->kind == 0x8A && index > object_first ? object_first + 1 + (part->nth & 1) : object_first);
    return index;
}
unsigned tg2v_serial, tg2v_overflow, tg2v_matched_pieces, tg2v_margin_pieces;
void tg2_video_reset(void) {
    tg2v_presentation_clear();
    tg2_road_phase_reset();
    tg2_highres_reset();
    tg2_actors_reset();
    tg2_hud_reset();
    tg2_effects_reset();
    tg2v_highres_wanted = 0;
#ifdef GEN_ENABLE_TRACE
    tg2v_actor_rows=tg2v_actor_row_mismatches=0;
#endif
    memset(&building, 0, sizeof building);
    memset(history, 0, sizeof history);
    tg2v_shown = NULL; current_actor=current_part=-1; object_open=object_wrap=0;
    tg2v_serial = tg2v_overflow = tg2v_matched_pieces = tg2v_margin_pieces = 0;
    tg2v_crop_race_ok = tg2v_crop_top_rows = tg2v_crop_bottom_ok = tg2v_presented_cropped = 0;
    tg2v_crop_frames = tg2v_crop_withheld = 0;
}
/* $8548 gives every skyline row the same scroll ($8638, $86AA). Atlas row 448
 * is the empty one above it. */
static void note_sky(void) {
    unsigned list = (tg2_mem32(0xFF231A) & 0xFFFFFF) + 0x3A, rows = tg2_word(g_ram, 0x1966);
    for (unsigned i = 0; i < rows && i < PRESENT_ROWS - 8; ++i)
        if (((tg2_mem16(list + 8 * i) + 8 + i) & 511) > 448) {
            building.time.sky = tg2_word(g_ram, 0x386C + 4 * i) & 511;
            return;
        }
    building.time.sky_sampled = 0;
}
/* The picture on the screen is always the newest one published: the V-int
 * shows it before the game may build another. */
const PictureTime *tg2v_newest_time(void) { return &history[tg2v_serial % HISTORY].time; }
int tg2_video_hook(uint32_t pc) {
    int actors = tg2_actors_active();
    if (pc == 0xB314) { object_lateral = (int16_t)g_cpu.D[1]; object_wrap = 0; }
    else if (pc == 0xB4D6) object_wrap = projection_wrap();
    if (pc == 0xB314 || pc == 0xB42E || pc == 0xB4D6) {
        if (actors || tg2_actors_logging()) tg2_actors_latch(pc);
    } else if (pc == 0xB584) {
        current_actor = (actors || tg2_actors_logging()) ?
            tg2_actors_object(actors ? &building.actors : NULL, building.count, object_wrap) : -1;
    } else if (pc == 0xB5FA && tg2_actors_logging()) tg2_actors_log_header();
    if (!tg2v_renderer_enabled())
        return 0;
#ifdef GEN_ENABLE_TRACE
    tg2v_pairs_projection(pc, object_wrap);
#endif
    if (pc == 0xB314) {
        object_begin();
        return 0;
    }
    if (pc == 0xB584) {
        current_part = object_part();
        if (current_actor >= 0) {
            building.actor_part[current_actor] = (short)(current_part < 0 ? -1 : building.parts[current_part].first);
            if (current_part >= 0 && !building.parts[current_part].kind)
                building.actors.actors[current_actor].identity = building.parts[current_part].place - CAR_PLACE;
        }
        return 0;
    }
    if (pc == 0x79D6) {
        if (tg2v_race60) tg2_road_phase_capture();
        return 0;
    }
    if (pc == 0xBA26) {
        int left = (int16_t)g_cpu.D[6], right = (int16_t)g_cpu.D[4];
        if (!building.banner) { building.banner_left = left; building.banner_right = right; }
        else {
            if (left < building.banner_left) building.banner_left = left;
            if (right > building.banner_right) building.banner_right = right;
        }
        building.banner = 1;
        return 0;
    }
    if (pc == 0xBD2C || pc == 0xBEFE || pc == 0xC46E || pc == 0xCA78 || pc == 0xCBDE) {
        tg2_tunnel_capture(&building.tunnel);
        return 0;
    }
    if (pc == 0x67EE) {
        /* The build starts right after a V-int's physics: $88C4 (view), $E1C4
         * (cars) and $681E..$688C copy every position within its first lines. */
        building.time.sky_sampled = building.time.sampled;
        building.time.sampled = tg2v_present_frame;
        building.tunnel.count = 0;
        building.count = building.part_count = 0; building.banner = 0;
        current_actor = current_part = -1; object_open = 0;
        tg2_actors_begin(&building.actors);
    }
    else if (pc == 0x6982) {
        unsigned index = tg2_word(g_ram, 0x22D8);
        if (index > 127)
            return 0;
        building.sat_size = (127 - index) * 8;
        if (building.sat_size > 512)
            building.sat_size = 512;
        unsigned src = tg2_mem32(0xFF2316) + index * 8;
        for (unsigned i = 0; i < building.sat_size; i++)
            building.sat[i] = g_ram[(src + i) & 65535];
        note_sky();
        building.serial = ++tg2v_serial;
        history[tg2v_serial % HISTORY] = building;
#ifdef GEN_ENABLE_TRACE
        tg2v_pairs_built(&building);
#endif
    } else if (pc == 0xB5FA && !tg2_word(g_ram, 0x189E)) {
        unsigned p = g_cpu.A[1] & 0xFFFFFF, header = g_cpu.A[0] & 0xFFFFFF;
        unsigned count = g_cpu.D[7] & 65535;
        if (count > 128)
            return 0;
        int x = (int16_t)g_cpu.D[1] + object_wrap, y = (int16_t)g_cpu.D[2] - (int16_t)tg2_mem16(header);
        unsigned attr = tg2_mem16(header + 2) | (g_cpu.D[5] & 65535);
        if (tg2_word(g_ram, 0x1878) != 0xFD66)
            x += (tg2_mem16(header + 2) & 0x800) ? (int16_t)g_cpu.D[6] : -(int16_t)g_cpu.D[6];
        /* The game's own horizontal cull: the whole group by its authored half
         * width ($B5FA..$B604), then each sprite by its cells ($B738..$B746).
         * A group's cells can reach further than its half width. */
        int left = (int16_t)g_cpu.D[3], half = (int16_t)g_cpu.D[6];
        int beside = left >= 256 || left + 2 * half < 0;
        for (unsigned i = 0; i < count; i++, p += 8) {
            unsigned sz = tg2_mem16(p + 2) >> 8, pa = tg2_mem16(p + 4);
            int pw = (((sz >> 2) & 3) + 1) * 8, ph = ((sz & 3) + 1) * 8;
            int px = x + (attr & 0x800 ? -(int16_t)tg2_mem16(p + 6) - pw : (int16_t)tg2_mem16(p + 6));
            int py = y + (int16_t)tg2_mem16(p);
            /* Original vertical occlusion/culling. X alone is expanded. */
            if (py >= (int16_t)tg2_word(g_ram, 0x1836) ||
                py + (int)(tg2_mem16(p + 2) & 255) >= (int16_t)tg2_word(g_ram, 0x1836) ||
                py + ph <= (int16_t)tg2_word(g_ram, 0x23E6))
                continue;
            if (building.count == MAX_PIECES) {
                ++tg2v_overflow;
                break;
            }
            Piece *piece = &building.pieces[building.count++];
            piece->actor = current_actor;
            piece->part = (short)current_part;
            piece->kind = tg2_word(g_ram,0x187C)&255;
            piece->x = px;
            piece->beside = (unsigned char)(beside || px - object_wrap >= (int16_t)tg2_word(g_ram, 0x23E0) ||
                                            px - object_wrap + pw <= (int16_t)tg2_word(g_ram, 0x23E2));
            piece->y = py + (int16_t)tg2_word(g_ram, 0x2452) - 128;
            piece->size = sz & 15;
            piece->attr = (((attr ^ (pa & 0x1800)) + (pa & 2047)) | tg2_word(g_ram, 0x234E)) & 65535;
            if (g_ram[0x22E8])
                piece->attr |= 0x8000;
        }
    }
    return 0;
}
#ifdef GEN_ENABLE_TRACE
const Scene *tg2v_scene_history(void) { return history; }
#endif
void tg2v_select_scene(const GVDP *v) {
    tg2v_matched_pieces = tg2v_margin_pieces = 0;
    tg2v_shown = NULL;
    unsigned base = tg2_sat_entry(v, 0);
    for (unsigned i = 0; i < HISTORY; ++i) {
        Scene *sc = &history[i];
        if (!sc->serial || (tg2v_shown && tg2v_shown->serial > sc->serial))
            continue;
        unsigned k = 0;
        while (k < sc->sat_size && sc->sat[k] == v->vram[(base + k) & 65535])
            ++k;
        if (k == sc->sat_size && k)
            tg2v_shown = sc;
    }
    if (tg2v_shown) memset(((Scene *)tg2v_shown)->sat_piece, 0xFF, sizeof tg2v_shown->sat_piece);
    if (tg2v_shown)
        for (unsigned n = tg2v_shown->count; n > 0; --n) {
            unsigned i=n-1; /* nearest first, like the backward SAT allocator */
            const Piece *p = &tg2v_shown->pieces[i];
            if (p->x < 0 || p->x + ((((p->size >> 2) & 3) + 1) * 8) > 256)
                ++tg2v_margin_pieces;
            for (unsigned k = 0; k < tg2v_shown->sat_size; k += 8) {
                const unsigned char *q = tg2v_shown->sat + k;
                if (tg2v_shown->sat_piece[k/8]<0 && ((tg2_word(q, 0) & 511) - 128) == (unsigned)p->y &&
                    ((tg2_word(q, 6) & 511) - 128) == (unsigned)p->x && (q[2] & 15) == p->size &&
                    tg2_word(q, 4) == p->attr) {
                    ((Scene *)tg2v_shown)->sat_piece[k / 8] = i;
                    ++tg2v_matched_pieces;
                    break;
                }
            }
        }
}
int tg2v_promoted_sat(int link) {
    return tg2v_shown && link<64 && tg2v_shown->sat_piece[link]>=0 &&
        tg2_actors_promoted(tg2v_shown->pieces[tg2v_shown->sat_piece[link]].actor);
}
void tg2v_prepare_actors(const GVDP *v) {
    tg2_actors_prepare(v,tg2v_shown?&tg2v_shown->actors:NULL);
    if (!tg2v_shown) return;
    for(unsigned j=0;j<tg2v_shown->count;++j) tg2_actors_note_native(j,tg2v_shown->pieces[j].kind);
    for(unsigned i=0;i<tg2v_shown->actors.count;++i) {
        /* Whether the game drew a whole object is a fact of its own picture:
         * between two pictures, a sprite may cross the native edge. */
        const Scene *s=tg2v_synthesizing && tg2v_shown->actor_part[i]>=0 ? tg2v_nearer_scene() : tg2v_shown;
        unsigned count=0,inside=0,matched=0,bad_position=0;
        const Tg2Actor *a=&s->actors.actors[i];
        for(unsigned j=0;j<s->count;++j) if(s->pieces[j].actor==(int)i) {
            const Piece *p=&s->pieces[j];++count;
            if(!tg2_actors_piece_expected(&s->actors,a,p->x,p->y,p->attr,p->size))++bad_position;
            int w=(((p->size>>2)&3)+1)*8;
            /* The game does not list what its cull takes, even if cells reach in. */
            if(!p->beside && p->x<256 && p->x+w>0) {
                ++inside;
                for(unsigned k=0;k<64;++k) if(s->sat_piece[k]==(int)j) {++matched;break;}
            }
        }
        tg2_actors_note_sat(i,count,inside,matched,bad_position);
    }
}
/* Replay just the host sprite ownership from the immutable row. The real
 * evaluator already ran once in the engine seam; this changes no VDP flags. */
void tg2v_actor_native_row(const GVDP *v,int line,int nw,const uint32_t *native,
                              uint32_t *out,GVDPRasterRow *free_row,unsigned short *owners) {
    *free_row=*tg2v_filter_layers;
    if(!free_row->display) {memset(owners,0,nw*sizeof *owners);memcpy(out,native,nw*sizeof *out);return;}
    unsigned char effect[256]={0},front[256]={0};
    unsigned char all[256]={0},all_hi[256]={0},kept[256]={0},hi[256]={0};
    int owner[256]; for(int x=0;x<nw;++x)owner[x]=-1;
    memset(owners,0,nw*sizeof *owners);
    int on_line=0,budget=tg2v_filter_layers->width;
    for (Tg2Sat sat = {0, 64}; sat.left; tg2_sat_advance(v, &sat)) {
        unsigned e=tg2_sat_entry(v, sat.link),sz=v->vram[(e+2)&65535],attr=tg2_word(v->vram,e+4);
        int y=(tg2_word(v->vram,e)&1023)-128,h=((sz&3)+1)*8,w=(((sz>>2)&3)+1)*8;
        if(line>=y && line<y+h) {
            if(++on_line>16 && !gvdp_unlimited_sprites())break;
            int xword=tg2_word(v->vram,e+6)&1023;
            if(!xword && on_line>1)break;
            int actor=tg2v_promoted_sat(sat.link), flame=tg2_actors_flame(sat.link);
            for(int dx=0;dx<w;++dx) {
                int x=xword-128+dx;
                if(x<0||x>=nw)continue;
                int sx=tg2_sprite_x(attr,dx,w),sy=tg2_sprite_y(attr,line-y,h);
                unsigned tile=tg2_sprite_tile(attr,sx,sy,h);
                unsigned c=tg2_tile_texel(v->vram,tile,sx,sy);
                if(!c)continue;
                int removed=actor || flame==2 || (flame && c!=5);
                c|=(attr>>9)&48;
                if(!all[x]){all[x]=c;all_hi[x]=!!(attr&0x8000);owner[x]=removed;}
                if(!removed && !kept[x]) {
                    kept[x]=c;hi[x]=!!(attr&0x8000);
                    /* Effects pass over a HUD tile that is redrawn later. */
                    front[x]=hi[x] && !tg2_hud_vector_tile((attr&~2047u)|tile);
                    int piece=tg2v_shown && sat.link<64?tg2v_shown->sat_piece[sat.link]:-1;
                    int tread=piece<0 && (c&15)==5 && tg2_actors_tread_sprite(attr,sz,y);
                    owners[x]=tread?TG2_FRONT_TREAD:piece<0?65535:piece+1;
                }
            }
            budget-=w;if(budget<=0 && !gvdp_unlimited_sprites())break;
        }
    }
    int offset=((int)free_row->width-nw)/2;
    tg2_effects_strip_row(v,line,nw,free_row,front,effect);
    tg2_actors_strip_plane_car(v,line,nw,free_row,hi,owners,effect);
    /* A full no-removal reconstruction is checked against the engine's own
     * captured sprite channels, independently of colour/palette equality. */
#ifdef GEN_ENABLE_TRACE
    if(tg2v_actor_audit<0)tg2v_actor_audit=getenv("TG2_ACTOR_AUDIT")!=NULL;
    if(tg2v_actor_audit) {
        ++tg2v_actor_rows;
        for(int x=0;x<nw;++x) {
            int k=x+offset;
            if(!!all[x]!=!!tg2v_filter_layers->opaque[k] || (all[x] && (all[x]!=tg2v_filter_layers->sprite[k] || all_hi[x]!=tg2v_filter_layers->high[k]))) ++tg2v_actor_row_mismatches;
        }
    }
#endif
    for(int x=0;x<nw;++x) if(owner[x]==1) {
        int k=x+offset;
        free_row->sprite[k]=kept[x];free_row->opaque[k]=!!kept[x];free_row->high[k]=hi[x];
        free_row->shadow_op[k]=free_row->hilite_op[k]=0;
    }
    uint8_t indices[GVDP_MAX_WIDTH];
    gvdp_compose_captured(free_row,indices);
    for(int x=0;x<nw;++x) {
        int k=x+offset;
        out[x]=owner[x]==1||effect[x]?genesis_dac_cram_to_argb(v->cram[indices[k]&63],indices[k]>>6):native[x];
    }
}
