#!/usr/bin/env python3
"""ROM-free regression: rows stay fresh beyond the old 16-bit serial limit."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SOURCE = r'''
#include <assert.h>
#include "app_config.h"
#include "video/genesis_vdp.h"
#include "tg2_highres.h"
#include "tg2_actors.h"
#include "tg2_effects.h"
#include "tg2_hud.h"
#include "tg2_sky.h"
/* The builder's other halves: this test only captures rows. */
void tg2_actors_paint(const Tg2ActorCanvas *c, int player) { (void)c; (void)player; }
void tg2_actors_paint_messages(const Tg2ActorCanvas *c) { (void)c; }
void tg2_effects_paint(const Tg2ActorCanvas *c) { (void)c; }
void tg2_hud_paint(const Tg2ActorCanvas *c) { (void)c; }
int tg2_frame_overdue(void) { return 0; }
int tg2_sky_enabled(void) { return 0; }
int tg2_sky_pixel(int line, int x) { (void)line; (void)x; return 0; }
void tg2_sky_paint(uint32_t *p, int stride, int width, int scale, int first) {
    (void)p; (void)stride; (void)width; (void)scale; (void)first;
}
AppConfig g_app_config;
static GVDP vdp;
int main(void) {
    g_app_config.internal_scale = 2;
    tg2_highres_reset();
    for (unsigned picture = 1; picture <= 131074; ++picture) {
        tg2_highres_picture_start();
        assert(tg2_highres_serial() == picture);
        /* A row not captured this picture must not look fresh. */
        assert(tg2_highres_row_serial()[100] != tg2_highres_serial());
        tg2_highres_capture_row(&vdp, 100, 0, 0);
        assert(tg2_highres_row_serial()[100] == tg2_highres_serial());
    }
    tg2_highres_reset();
    assert(tg2_highres_serial() == 0);
    assert(tg2_highres_row_serial()[100] == 0);
    return 0;
}
'''

with tempfile.TemporaryDirectory(prefix='tg2-serial-') as temp:
    path = Path(temp)
    (path / 'serial.c').write_text(SOURCE)
    subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-O1',
                    '-I' + str(ROOT / 'game'),
                    '-I' + str(ROOT / 'segagenesisrecomp/runner'),
                    '-I' + str(ROOT / 'segagenesisrecomp/runner/include'),
                    str(path / 'serial.c'), str(ROOT / 'game/tg2_highres.c'),
                    str(ROOT / 'game/tg2_road_fit.c'),
                    '-lm', '-o', str(path / 'serial')], check=True)
    env = dict(os.environ)
    env.pop('TG2_HIGHRES_SCALE', None)
    subprocess.run([str(path / 'serial')], env=env, check=True)
print('PASS: 131074 pictures retain fresh/stale row identity, then reset')
