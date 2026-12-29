#!/usr/bin/env python3
"""Compare synthesized 60 fps pictures at N x with 1x and with the real ones.

Reads two runs of the same drive by tools/tg2_pair_check.py (one at 1x, one at
N x), each made with TG2_PICTURE_LOG=<run>/pictures.bin and
TG2_ACTOR_TRACE=<run>/actors.csv. For every synthesized picture, against the
real pictures shown before and after it:

  drawings  what is drawn as a vector or left native (cars, objects, crash,
            jump, flames and dust, messages, HUD, weather, tunnel) is what one
            of the two real pictures has. A tunnel moves between them when they
            show the same arrangement, and else holds, as it always does at 1x
  actors    each car or object that both real pictures draw is there, is a
            vector if it is one in both, and lies between their places and sizes
            and as much of it is painted
  picture   everything else, the player's car included: in tiles of 8x8 native
            pixels away from the actors, the N x picture differs from the 1x
            picture of the same frame, and has detail finer than a native
            pixel, about as much as the real pictures have around that tile

Exit 1 when anything is found. The picture part finds what to look at: its
limits are for the mean of a tile, in 8-bit steps.

  python3 tools/check_race60_highres.py build/pair/canada/q1 build/pair/canada/q4
"""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import sys

import numpy as np

NAMES = ('vector_cars', 'native_cars', 'vector_objects', 'native_objects', 'plane_car', 'unknown_car', 'jump',
         'flat', 'messages')
TILE = 8


def pictures(path):
    """Frame, whether it is synthesized, and rows x columns x (R, G, B, detail)."""
    with path.open('rb') as f:
        while len(head := f.read(24)) == 24:
            magic, frame, width, rows, num, den = np.frombuffer(head, '<u4')
            assert magic == 0x31434950
            data = f.read(int(width * rows * 4))
            if len(data) < width * rows * 4:
                return
            yield int(frame), bool(num and num < den), np.frombuffer(data, np.uint8).reshape(int(rows), int(width), 4)


def drawings(path):
    """Per frame: whether it is synthesized, what it draws, and the frames that
    show its two real pictures by themselves (None when a late frame hid one)."""
    rows, pairs, shown = {}, {}, {}
    for line in path.open():
        if line.startswith('T,'):
            frame, a, b, num, _ = map(int, line.split(',')[1:])
            pairs[frame] = a, b
            if not num:
                shown.setdefault(a, frame)
        if line.startswith('N,'):
            f = line.rstrip('\n').split(',', 13)
            row = dict(zip(NAMES, map(int, f[4:13])), **json.loads(f[13]))
            row['weather'] = row.pop('weather_particles')
            rows[int(f[1])] = [f[2] != '0' and int(f[2]) < int(f[3]), row]
    for frame, row in rows.items():
        ends = [shown.get(s) for s in pairs.get(frame, ())]
        row.append(ends if row[0] and all(e in rows and not rows[e][0] for e in ends) else None)
    return rows


def check_drawings(rows, found):
    seen, tunnel = Counter(), Counter()
    for frame, (made, row, ends) in sorted(rows.items()):
        for name in NAMES[4:] + ('weather', 'tunnel_bands'):
            seen[name] += bool(row[name])
        if not ends:
            continue
        a, b = (rows[e][1] for e in ends)
        for name in ('native_cars', 'plane_car', 'unknown_car', 'jump', 'flat', 'messages', 'weather', 'tunnel_bands',
                     'hud_native_pieces', 'hud_vector_tiles'):
            if not min(a[name], b[name]) <= row[name] <= max(a[name], b[name]):
                found.append(('drawing', frame, f'{name} {a[name]} -> {row[name]} -> {b[name]}'))
        if row['tunnel_bands'] and a['tunnel_bands'] and b['tunnel_bands'] and frame - 1 in rows:
            still = row['tunnel_interpolated'] == rows[frame - 1][1]['tunnel_interpolated']
            tunnel['held, as at 1x' if still else 'between'] += 1
    return dict(frames_with=dict(seen), tunnel_pictures=dict(tunnel))


def check_actors(path, rows, scale, boxes, found):
    shown = {}
    for r in csv.DictReader(path.open()):
        key = ('car', r['identity'], r['object'], r['record']) if r['car'] == '1' else (f'{int(r["kind"]):02X}', r['identity'], r['lateral'], r['record'])
        shown.setdefault(int(r['frame']), {})[key] = (int(r['promoted']), int(r['vector']), float(r['x']), float(r['y']),
                                                     float(r['size']), int(r['pixels']), int(r['blocked']))
        if r['promoted'] == '1' and not (key[2] == '0' and key[0] == 'car' and float(r['depth']) <= 0):
            boxes.setdefault(int(r['frame']), []).append([int(r[k]) for k in ('left', 'top', 'right', 'bottom')])
    checked = Counter()
    for frame, (_, _, ends) in sorted(rows.items()):
        if not ends or not all(f in shown for f in (frame, *ends)):
            continue
        a, b = (shown[e] for e in ends)
        for key in a.keys() & b.keys():
            p, q, m = a[key], b[key], shown[frame].get(key)
            if min(p[5], q[5]) < scale * scale:         # less than a native pixel
                continue
            checked['car' if key[0] == 'car' else 'object'] += 1
            name = f'{key[0]} {key[1]}'
            if m and m[6] and m[5] < min(p[5], q[5]):    # behind something nearer
                checked['behind something'] += 1
                continue
            if m is None or not m[5]:
                found.append(('missing', frame, f'{name} pixels {p[5]} -> {m and m[5]} -> {q[5]} promoted {m and m[0]}'))
                continue
            if m[:2] not in (p[:2], q[:2]):
                found.append(('native', frame, f'{name} {p[:2]} -> {m[:2]} -> {q[:2]}'))
            if min(p[5], q[5]) > 200 and m[5] < .5 * min(p[5], q[5]):
                found.append(('covered', frame, f'{name} pixels {p[5]} -> {m[5]} -> {q[5]}'))
            for i, what, slack in ((2, 'x', 1), (3, 'y', 1), (4, 'size', .002)):
                if not min(p[i], q[i]) - slack <= m[i] <= max(p[i], q[i]) + slack:
                    found.append(('place', frame, f'{name} {what} {p[i]:.3f} -> {m[i]:.3f} -> {q[i]:.3f}'))
    return dict(checked)


def tiles(values):
    h, w = (n // TILE * TILE for n in values.shape)
    return values[:h, :w].reshape(h // TILE, TILE, w // TILE, TILE).mean((1, 3))


def near(values, pick):
    """The largest or smallest value of each tile and the eight around it."""
    pad = np.pad(values, 1, mode='edge')
    return pick.reduce([pad[1 + i:pad.shape[0] - 1 + i, 1 + j:pad.shape[1] - 1 + j] for i in (-1, 0, 1) for j in (-1, 0, 1)])


def away(boxes, scale, shape):
    """The tiles that no actor reaches. The 1x picture has it in the next of its
    drawn sizes, up to twice as tall and wide."""
    free = np.ones(shape, bool)
    for x0, y0, x1, y1 in boxes:
        wide = (x1 - x0) // 2
        x0, y0, x1 = x0 - wide, y0 - (y1 - y0), x1 + wide
        x0, y0, x1, y1 = (int(v // (scale * TILE)) for v in (x0, y0, x1 - 1, y1 - 1))
        free[max(0, y0 - 1):max(0, y1 + 2), max(0, x0 - 1):max(0, x1 + 2)] = False
    return free


def check_pictures(low, high, limit, scale, rows, boxes, found):
    window, checked, seen, worst = {}, 0, 0, Counter()
    stream = zip(pictures(low), pictures(high))
    for (f1, made1, one), (fn, made, big) in stream:
        assert f1 == fn and made1 == made and one.shape == big.shape, (f1, fn, one.shape, big.shape)
        change = np.abs(one[..., :3].astype(np.int16) - big[..., :3]).max(-1)
        window[fn] = (made, tiles(change), tiles(big[..., 3]))
        frame = fn - 5
        window.pop(fn - 11, None)
        ends = rows[frame][2] if frame in window and frame in rows else None
        if not ends or not all(e in window for e in ends):
            continue
        checked += 1
        free = away([box for f in (frame, *ends) for box in boxes.get(f, ())], scale, window[frame][1].shape)
        seen += free.mean()
        _, change, detail = window[frame]
        a, b = (window[e] for e in ends)
        over = change - np.maximum(near(a[1], np.maximum), near(b[1], np.maximum))
        more = detail - np.maximum(near(a[2], np.maximum), near(b[2], np.maximum))
        less = np.minimum(near(a[2], np.minimum), near(b[2], np.minimum)) - detail
        for what, value in (('differs from 1x', over), ('more detail', more), ('less detail', less)):
            value = np.where(free, value, 0)
            y, x = np.unravel_index(value.argmax(), value.shape)
            worst[what] = max(worst[what], round(float(value[y, x]), 1))
            if value[y, x] > limit:
                found.append(('picture', frame, f'{what} by {value[y, x]:.1f} at x {x * TILE} y {y * TILE}, {int((value > limit).sum())} tiles', value[y, x]))
    return dict(checked=checked, part_checked=round(seen / max(checked, 1), 2), worst=dict(worst))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('low', type=Path, help='the run at 1x')
    p.add_argument('high', type=Path, help='the run at N x')
    p.add_argument('--scale', type=int, default=4, help='N')
    p.add_argument('--limit', type=float, default=20)
    p.add_argument('--list', type=int, default=20)
    a = p.parse_args()
    found, boxes, rows = [], {}, drawings(a.high / 'pairs.csv')
    result = dict(synthesized=sum(row[0] for row in rows.values()), drawings=check_drawings(rows, found),
                  actors=check_actors(a.high / 'actors.csv', rows, a.scale, boxes, found),
                  picture=check_pictures(a.low / 'pictures.bin', a.high / 'pictures.bin', a.limit, a.scale, rows, boxes, found))
    result['found'] = dict(Counter(f[0] for f in found))
    print(json.dumps(result))
    shown = Counter()
    for kind, frame, text, *_ in sorted(found, key=lambda f: -f[3] if len(f) > 3 else f[1]):
        shown[kind] += 1
        if shown[kind] <= a.list:
            print(f'  {kind:8} frame {frame}: {text}')
    return int(bool(found))


if __name__ == '__main__':
    sys.exit(main())
