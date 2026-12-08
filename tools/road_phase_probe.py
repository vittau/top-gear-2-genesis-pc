#!/usr/bin/env python3
"""Task 45 evidence: does the road emitter's per-line variant follow from
(depth table, track position) alone?

Enters a race through the password route, drives it, and on every frame reads
in ONE poll player 1's emitter inputs ($0079D6: view position $FF1946, first
line $FF1966, limit $FF17BC, depth table $FF065E, row kinds $FF2F4A, phase
patterns $FF8EBC, descriptor $FF241C) and its per-line output signature
($FF5F78, the H-offset each sub-emitter writes). It re-derives every line's variant in
Python and reports how often that matches the signature the game wrote.
Read-only: nothing is written to the guest.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from tg2_runner import Runner  # noqa: E402
from check_highres import TRACKS, enter_race_password  # noqa: E402

# Sub-emitter -> the H-offset word it stores at $FF6046+2*line (stock tables
# $7B08 / $7CE4 / $7E78 hold the sub-emitter addresses; see docs/tasks/45).
SIGNATURE = {0x7B88: 0x0090, 0x7BA4: 0xFF70, 0x7BC4: 0x0000, 0x7BEC: 0x0000,
             0x7C14: 0x0048, 0x7C3E: 0xFFB8}
# Player 1's emitter is $0079D6 (view position $FF1946 = record +$7C, first
# line $FF1966, depth table $FF065E, signature table $FF5F78); $007A10/$7A54
# is player 2's ($FF1D9E, $FF1DBE, $FF0C5E, $FF6046).
READS = [('pos', 0x1946, 4), ('first', 0x1966, 2), ('limit', 0x17BC, 2),
         ('desc', 0x241C, 4), ('z', 0x065E, 6 * 224), ('kinds', 0x2F4A, 0x800),
         ('pattern', 0x8EBC, 0x500), ('sig', 0x5F78, 2 * 224),
         ('built', 0x23B4, 2), ('list', 0x231E, 4), ('p1pos', 0x18CA, 4)]


def word(b: bytes, i: int) -> int:
    return int.from_bytes(b[i:i + 2], 'big')


def jump_table(rom: bytes, base: int) -> list[int]:
    return [int.from_bytes(rom[base + 4 * i:base + 4 * i + 4], 'big') for i in range(32)]


def variants(s: dict, table: list[int], pos: int | None = None) -> dict[int, int]:
    """Line -> sub-emitter address, exactly as $7A9A..$7B06 computes it."""
    d5 = s['pos'] if pos is None else pos
    seg = (d5 >> 16) & 0xFFFF
    kind = s['kinds'][seg % len(s['kinds'])]
    a0 = 4 * kind
    low = d5 & 0xFFFF
    d1 = (low >> 14) & 3
    d5w = (low >> 4) & 0x3FF
    out = {}
    for line in range(s['first'], min(s['limit'], 224)):
        d0 = (word(s['z'], 6 * line) + d5w) & 0xFFFF
        if d0 & 0x8000:
            d0 = 0x7FFF
        d0 = ((d0 >> 10) & 0x3F) + d1
        at = a0 + d0
        out[line] = table[s['pattern'][at] & 15] if at < len(s['pattern']) else None
    return out


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--track', default='cologne', choices=sorted(TRACKS))
    p.add_argument('--frames', type=int, default=600)
    p.add_argument('--port', type=int, default=4496)
    p.add_argument('--exe', type=Path, default=ROOT / 'build/TG2Recomp')
    p.add_argument('--rom', type=Path, default=Path.home() / 'roms/genesis/tg2.bin')
    p.add_argument('--out', type=Path, default=ROOT / 'build/task45/phase')
    a = p.parse_args()
    out = a.out / a.track
    out.mkdir(parents=True, exist_ok=True)
    rom = a.rom.read_bytes()
    info = TRACKS[a.track]
    r = Runner(port=a.port, out=out, exe=a.exe.resolve(), rom=a.rom.resolve(),
               widescreen='off', max_frames=400000,
               env_extra={'TG2_RACE_60FPS': '0', 'TG2_HIGHRES_SCALE': '1'},
               extra_args=['--turbo'], timeout=120)
    r.start()
    samples, stats = [], dict(frames=0, lines=0, matched=0, unknown=0)
    try:
        enter_race_password(r, a.port, out, info['country'], info['stage'], info.get('slot', 0))
        pad, previous, history = 0, None, []
        for _ in range(a.frames):
            st, replies = r.step_commands(pad, [('read_ram', dict(addr=f'0x{addr:04X}', size=size))
                                                for _, addr, size in READS])
            raw = {name: bytes.fromhex(rep['hex']) for (name, _, _), rep in zip(READS, replies)}
            s = dict(pos=int.from_bytes(raw['pos'], 'big'), first=word(raw['first'], 0),
                     limit=word(raw['limit'], 0), z=raw['z'], kinds=raw['kinds'],
                     pattern=raw['pattern'], built=word(raw['built'], 0),
                     list=int.from_bytes(raw['list'], 'big'))
            desc = int.from_bytes(raw['desc'], 'big') & 0xFFFFFF
            flags = rom[desc + 3] if desc < len(rom) else 0
            table = jump_table(rom, 0x7CE4 if flags & 8 else 0x7E78 if flags & 16 else 0x7B08)
            # The poll can land between a picture's view snapshot and its
            # emitter run, so the signature may still belong to the previous
            # inputs: score the newest input set that explains it.
            history = ([s] + history)[:3]
            best = None
            for lag, h in enumerate(history):
                match = total = unknown = 0
                for line, target in variants(h, table).items():
                    expect = SIGNATURE.get(target)
                    if expect is None:
                        unknown += 1
                        continue
                    total += 1
                    match += word(raw['sig'], 2 * line) == expect
                if best is None or match - total > best[0] - best[1]:
                    best = (match, total, unknown, lag)
            match, total, unknown, lag = best
            stats['lag%d' % lag] = stats.get('lag%d' % lag, 0) + 1
            stats['frames'] += 1
            stats['lines'] += total
            stats['matched'] += match
            stats['unknown'] += unknown
            seg = (s['pos'] >> 16) & 0xFFFF
            samples.append(dict(frame=st.frame, pos=s['pos'], speed=st.speed,
                                p1pos=int.from_bytes(raw['p1pos'], 'big'),
                                kind=s['kinds'][seg % len(s['kinds'])], built=s['built'], list=s['list'],
                                first=s['first'], limit=s['limit'], flags=flags,
                                lines=total, matched=match, unknown=unknown, lag=lag))
            lat = st.lat_units
            d = 0.0 if previous is None else lat - previous
            u = -1.0 * lat - 4.0 * d
            pad = 0x10 | (0x08 if u > 9.0 else 0x04 if u < -9.0 else 0)
            previous = lat
    finally:
        r.stop()
    (out / 'samples.json').write_text(json.dumps(samples) + '\n')
    stats['match_ratio'] = round(stats['matched'] / max(stats['lines'], 1), 5)
    (out / 'summary.json').write_text(json.dumps(stats, indent=1) + '\n')
    print(json.dumps(stats))
    return 0


if __name__ == '__main__':
    sys.exit(main())
