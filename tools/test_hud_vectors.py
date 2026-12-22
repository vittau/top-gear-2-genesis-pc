#!/usr/bin/env python3
"""Check that the vector HUD recognises every state of the race HUD.

Compiles the real game/tg2_hud.c against stubs and fills VRAM the way the game
does, straight from the ROM: the circuit maps of all 64 races (unpacked with
the game's own routine $4512, called by $378C), then every rev counter, nitro,
gear, damage, digit, text and marker state. A state the vectors do not accept
would silently stay native in a race. No game instance; about a second.
--sheets writes native/vector contact sheets (needs Pillow).

  python3 tools/test_hud_vectors.py [--rom PATH] [--sheets build/hud-vectors]
"""
import argparse
import ctypes
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
TABLE, TILES, POINTS, INDEX = 0x1B8E8, 0x3D * 32, 0x2554, 0x2F4A
LEFT, RIGHT, MARK_1P, MARK_1ST = range(4)
MIN_LIKENESS = {'maps': 0.75, 'instruments': 0.85}

STUB = r'''
#include "%(hud)s"
uint8_t g_rom[0x400000], g_ram[0x10000];
int tg2_highres_scale(void) { return 4; }
int cell_tile(int s, int cx, int cy) { layout_init(); return s_cell_tile[s][cy][cx]; }
/* Dominant labels at 4x (256x320) and the native picture (64x80) of one
 * surface. Returns the tiles left native within the cells asked about. */
int check(const unsigned char *vram, int s, int x0, int y0, int x1, int y1,
          unsigned char *labels, unsigned char *native) {
    static GVDP v;
    memcpy(v.vram, vram, sizeof v.vram);
    tg2_hud_reset();
    tg2_hud_prepare(&v);
    int bad = 0;
    for (int cy = y0; cy < y1; ++cy)
        for (int cx = x0; cx < x1; ++cx)
            bad += s_cell_tile[s][cy][cx] >= 0 && !s_surf[s].tile_ok[cy * (SURF_W / 8) + cx];
    memset(labels, 0, 256 * 320);
    memset(native, 0, 64 * 80);
    for (int y = 0; y < s_surf[s].h * 4; ++y)
        for (int x = 0; x < s_surf[s].w * 4; ++x) {
            const Texel *t = &s_surf[s].px[y][x];
            int best = 0, sum = 0;
            for (int i = 0; i < 3; ++i) { sum += t->weight[i]; if (t->weight[i] > t->weight[best]) best = i; }
            labels[y * 256 + x] = sum >= 128 ? t->label[best] : 0;
            native[y / 4 * 64 + x / 4] = native_label(s, x / 4, y / 4);
        }
    return bad;
}
'''


def unpack(rom, at):
    """The game's LZ/run decompressor, routine $4512."""
    out = bytearray()
    word = lambda i: out[i] << 8 | out[i + 1]
    while True:
        c = rom[at]
        at += 1
        if c & 0x80:
            if not c & 0x40:
                distance, count = (c & 0x3F) + 3, 3
            elif c & 0x20:
                distance, count = ((c & 0x1F) << 8 | rom[at]) + 3, rom[at + 1] + 5
                at += 2
            else:
                distance, count = ((c & 3) << 8 | rom[at]) + 3, ((c & 0x1C) >> 2) + 4
                at += 1
            for _ in range(count):
                out.append(out[-distance])
        elif not c & 0x40:
            if not c & 0x3F:
                return bytes(out)
            out += rom[at:at + (c & 0x3F)]
            at += c & 0x3F
        elif c & 0x20:
            out += (out[-2:] * ((c & 15) + 2)) if c & 0x10 else out[-1:] * ((c & 15) + 3)
        elif c & 0x10:
            step, value = word(len(out) - 2) - word(len(out) - 4), word(len(out) - 2)
            for _ in range((c & 15) + 2):
                value = value + step & 0xFFFF
                out += value.to_bytes(2, 'big')
        else:
            step, value = out[-1] - out[-2], out[-1]
            for _ in range((c & 15) + 3):
                value = value + step & 0xFF
                out.append(value)


def load(rom, race):
    """(ram bytes to poke, vram) for one race, as $378C and $FB0E leave them."""
    long = lambda a: int.from_bytes(rom[a:a + 4], 'big')
    descriptor = long(TABLE + race * 4)
    step = int.from_bytes(rom[descriptor + 0x22:descriptor + 0x24], 'big')
    block = unpack(rom, long(descriptor + 0x1C))
    count, points, art = (int.from_bytes(block[i:i + 2], 'big') for i in (0, 2, 4))
    total = (count << 8) // step
    total -= total & 1
    path = bytearray()
    for i in range(total):
        k = i * step >> 8
        path += bytes((block[points + k], block[points + count + k]))
    vram = bytearray(0x10000)
    vram[TILES:TILES + 0x400] = block[art:art + 0x400]
    for i in range(8):
        a = TILES + 0x400 + i * 0x80
        vram[a:a + 0x40] = block[art + 0x400 + i * 0x40:art + 0x440 + i * 0x40]
    return bytes(path), bytes(vram)


class Hud:
    """The compiled HUD plus a VRAM image to fill."""

    def __init__(self, rom, directory):
        source, library = Path(directory) / 'stub.c', Path(directory) / 'hud.so'
        source.write_text(STUB % dict(hud=ROOT / 'game/tg2_hud.c'))
        runner = ROOT / 'segagenesisrecomp/runner'
        subprocess.run([os.environ.get('CC', 'cc'), '-shared', '-fPIC', '-O2', '-w', f'-I{ROOT / "game"}',
                        f'-I{runner}', f'-I{runner / "include"}', str(source), '-o', str(library), '-lm'], check=True)
        self.dll, self.rom = ctypes.CDLL(str(library)), rom
        self.ram = (ctypes.c_uint8 * 0x10000).in_dll(self.dll, 'g_ram')
        ctypes.memmove((ctypes.c_uint8 * 0x400000).in_dll(self.dll, 'g_rom'), rom, len(rom))
        self.vram = bytearray(0x10000)

    def put(self, s, cx, y, rom, rows):
        """Copy an 8-pixel wide ROM column to pixel row y of a cell column."""
        for i in range(rows):
            a = self.dll.cell_tile(s, cx, (y + i) // 8) * 32 + (y + i) % 8 * 4
            self.vram[a:a + 4] = self.rom[rom + i * 4:rom + i * 4 + 4]

    def check(self, s, x0, y0, x1, y1):
        labels, native = ctypes.create_string_buffer(256 * 320), ctypes.create_string_buffer(64 * 80)
        bad = self.dll.check(bytes(self.vram), s, x0, y0, x1, y1, labels, native)
        self.vram = bytearray(0x10000)
        return bad, labels.raw, native.raw


def maps(hud):
    for race in range(64):
        path, hud.vram = load(hud.rom, race)
        ctypes.memset(hud.ram, 0, len(hud.ram))
        hud.ram[POINTS:POINTS + len(path)] = path
        last = len(path) // 2 - 1
        hud.ram[INDEX:INDEX + 512] = bytes(min(i, last, 255) for i in range(512))
        yield f'map {race}', (0, 0, 64, 48), hud.check(RIGHT, 0, 0, 8, 6)


def instruments(hud):
    """Every state of every other piece, at the place the game shows it."""
    def revs(f):
        rom = 0xA15CE + f * 0x140
        for cx, y, rows in ((0, 8, 16), (1, 0, 16), (2, 0, 16), (3, 0, 10), (4, 0, 8), (5, 0, 8)):
            hud.put(LEFT, cx, y, rom, rows)
            rom += 32 * (1 if cx > 3 else 2)
    for f in range(13):
        revs(f)
        yield f'revs {f}', (0, 0, 48, 24), hud.check(LEFT, 0, 0, 6, 1)
    for f in range(10):
        for i in range(7):
            hud.put(LEFT, i, 32, 0xA260E + f * 0xE0 + i * 32, 8)
        yield f'nitro {f}', (0, 32, 56, 40), hud.check(LEFT, 0, 4, 7, 5)
    for f in range(15):
        for i in range(6):
            hud.put(LEFT, i, 48, 0xA2ECE + f * 0xC0 + i * 32, 8)
        yield f'gear {f}', (0, 48, 48, 56), hud.check(LEFT, 0, 6, 6, 7)
    zones = ((0xA3B8E, 0x60, ((1, 56), (1, 64), (1, 72))), (0xA3A0E, 0x60, ((4, 56), (4, 64), (4, 72))),
             (0xA3D0E, 0x80, ((2, 56), (2, 64), (3, 56), (3, 64))), (0xA3F0E, 0x40, ((2, 72), (3, 72))))
    for state in range(256):
        for z, (rom, size, cells) in enumerate(zones):
            for i, (cx, y) in enumerate(cells):
                hud.put(LEFT, cx, y, rom + (state >> z * 2 & 3) * size + i * 32, 8)
        yield f'damage {state}', (8, 56, 40, 80), hud.check(LEFT, 1, 7, 5, 10)
    for f in range(10):
        revs(0)                                 # shares the digits' upper tile
        hud.put(LEFT, 3, 10, 0xA108E + 8 + f * 64, 14)
        yield f'digit {f}', (24, 10, 32, 24), hud.check(LEFT, 3, 1, 4, 3)
    text = '0123456789STNDRHKM/PLAUO'
    for word in ('MANUAL', 'AUTO', 'MPH', 'KPH', 'LAP', 'ST', 'ND', 'RD', 'TH', '/'):
        for i, c in enumerate(word):
            hud.put(LEFT, i, 40, 0xA0D4E + text.index(c) * 32, 8)
        yield word, (0, 40, 56, 48), hud.check(LEFT, 0, 5, 7, 6)
    for k, name in ((0, '1P'), (2, '1ST'), (3, '2ND'), (4, '3RD')):
        for s in (MARK_1P, MARK_1ST):
            hud.put(s, 0, 0, 0xA400E + k * 128, 16)
            hud.put(s, 1, 0, 0xA400E + k * 128 + 64, 16)
            yield f'marker {name}', (0, 0, 16, 16), hud.check(s, 0, 0, 2, 2)


def likeness(item):
    """Share of the piece's native pixels whose 4x4 block mostly shows the same
    ink. Slanted edges cost a few percent; a broken glyph costs a lot more."""
    _, (x0, y0, x1, y1), (_, labels, native) = item
    same = total = 0
    for y in range(y0, y1):
        for x in range(x0, x1):
            want = native[y * 64 + x]
            block = b''.join(labels[(y * 4 + i) * 256 + x * 4:(y * 4 + i) * 256 + x * 4 + 4] for i in range(4))
            if want or any(block):
                total += 1
                same += block.count(want) >= 8
    return same / max(total, 1)


def sheet(out, items, columns):
    """Native above vector for each item, at 4x."""
    from PIL import Image
    colours = [40, 60, 90] * 16
    for label, rgb in ((3, (190, 40, 0)), (5, (0, 0, 0)), (8, (230, 0, 0)), (9, (0, 230, 0)), (10, (170, 200, 255)),
                       (11, (255, 240, 40)), (12, (220, 220, 220)), (14, (100, 100, 100))):
        colours[label * 3:label * 3 + 3] = rgb
    w = max(b[2] - b[0] for _, b, _ in items) * 4 + 8
    h = max(b[3] - b[1] for _, b, _ in items) * 8 + 16
    image = Image.new('P', (columns * w, (len(items) + columns - 1) // columns * h))
    image.putpalette(colours)
    for i, (_, box, (_, labels, native)) in enumerate(items):
        x, y = i % columns * w, i // columns * h
        big = tuple(v * 4 for v in box)
        image.paste(Image.frombytes('P', (64, 80), native).resize((256, 320), Image.NEAREST).crop(big), (x, y))
        image.paste(Image.frombytes('P', (256, 320), labels).crop(big), (x, y + big[3] - big[1] + 4))
    image.convert('RGB').save(out)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--rom', type=Path, default=Path.home() / 'roms/genesis/tg2.bin')
    p.add_argument('--sheets', type=Path, help='directory for the contact sheets')
    a = p.parse_args()
    (ROOT / 'build').mkdir(exist_ok=True)
    failed = 0
    with tempfile.TemporaryDirectory(prefix='hud-vectors-', dir=ROOT / 'build') as tmp:
        hud = Hud(a.rom.read_bytes(), tmp)
        for name, items in (('maps', list(maps(hud))), ('instruments', list(instruments(hud)))):
            bad = [i[0] for i in items if i[2][0]]
            alike = sorted((round(likeness(i), 3), i[0]) for i in items)
            odd = [i for i in alike if i[0] < MIN_LIKENESS[name]]
            failed += len(bad) + len(odd)
            print(f'{name}: {len(items) - len(bad)}/{len(items)} states drawn as vectors; native: {bad}')
            print(f'{name}: likeness to the native art {alike[0][0]} or better; below {MIN_LIKENESS[name]}: {odd}; lowest: {alike[:6]}')
            if a.sheets:
                a.sheets.mkdir(parents=True, exist_ok=True)
                sheet(a.sheets / f'{name}.png', [i for i in items if not i[0].startswith('damage') or int(i[0][7:]) % 85 == 0
                                                 or i[0] == 'damage 228'], 8)
    return bool(failed)


if __name__ == '__main__':
    sys.exit(main())
