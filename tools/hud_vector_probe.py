#!/usr/bin/env python3
"""Check the N x vector HUD, effects and cars on real races (tasks 46-48).

Boots each requested race headless and uncapped, drives it for a moment and
reads the renderer's own counters: a HUD piece the vectors do not recognise
stays native and is counted in `hud_native_pieces`. A race passes when every
piece was recognised, the circuit map included, the player's car and every
projected rival were vectors in every sample, and all execution manifests are
empty. One runtime at a time; a race takes a few seconds.

With --crash the car then keeps leaving the road at speed, and the race also
needs wheel dust, none of it native, the player's car never in an unknown
drawing and (unless it rains or snows, when the game has neither) a crash spin
or rollover drawn as vectors.

  python3 tools/hud_vector_probe.py --races 0-15 --out build/hud-vector
  python3 tools/hud_vector_probe.py --races 0,20 --crash --out build/hud-crash
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from tg2_runner import Runner, manifest_counts  # noqa: E402
import readme_shots  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]


def races(text: str):
    for part in text.split(','):
        lo, _, hi = part.partition('-')
        yield from range(int(lo), int(hi or lo) + 1)


def check(index: int, a) -> dict:
    out = (a.out / f'race-{index:02d}').resolve()
    r = Runner(port=a.port, out=out, exe=a.exe, rom=a.rom, widescreen='16:9', uncapped=True,
               env_extra={'TG2_HIGHRES_SCALE': str(a.scale)})
    worst, seen, frames, fewest, plain = 0, {}, 0, 99, 0
    r.start()
    try:
        state, _ = readme_shots.enter_race(r, out, index // 4, index % 4)
        if state is None:
            raise SystemExit(f'race {index}: never started')
        pad, prev, start = 0, None, r.frame()
        limit = a.frames + (a.crash_frames if a.crash else 0)
        while (now := r.frame() - start) < limit:
            st, extra = r.step_commands(pad, [('tg2_video', {})])
            u = -st.lat_units - 4 * (0 if prev is None else st.lat_units - prev)
            prev = st.lat_units
            pad = 0x10 | (0x08 if u > 9 else 0x04 if u < -9 else 0)
            turn = (now - a.frames) % 720                # back to speed, then off the road
            if now >= a.frames and turn >= 480:
                pad = 0x10 | (0x08 if (now - a.frames) // 720 % 2 else 0x04)
            if extra[0]['hud_vector_tiles']:
                frames += 1
                worst = max(worst, extra[0]['hud_native_pieces'])
                fewest = min(fewest, extra[0]['vector_cars'])
                if now < a.frames:
                    plain = max(plain, extra[0]['native_cars'])
            seen = extra[0]
        r.screenshot('shot.png')
    finally:
        r.stop()
    manifests = manifest_counts(out)
    crash = {k: seen.get(k) for k in ('crash_frames', 'roll_frames', 'jump_frames', 'wheel_dust', 'native_dust', 'unknown_car')} if a.crash else {}
    crashed = not a.crash or bool(crash['wheel_dust'] and not crash['native_dust'] and not crash['unknown_car']
                                  and (crash['crash_frames'] or seen.get('weather_particles')))
    return dict(race=index, frames=frames, native_pieces=worst, fewest_vector_cars=fewest, native_cars=plain, weather=seen.get('weather_particles'),
                tunnels=seen.get('tunnel_pictures'), manifests=manifests, **crash,
                ok=crashed and frames > 0 and worst == 0 and fewest > 0 and plain == 0 and not any(manifests.values()))


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--races', default='0-63', help='race indices, country * 4 + slot')
    p.add_argument('--frames', type=int, default=120)
    p.add_argument('--crash', action='store_true', help='also leave the road until the car crashes')
    p.add_argument('--crash-frames', type=int, default=2880)
    p.add_argument('--scale', type=int, default=2)
    p.add_argument('--out', type=Path, default=ROOT / 'build/hud-vector')
    p.add_argument('--exe', type=Path, default=ROOT / 'build/TG2Recomp')
    p.add_argument('--rom', type=Path, default=Path.home() / 'roms/genesis/tg2.bin')
    p.add_argument('--port', type=int, default=4730)
    a = p.parse_args()
    results = []
    for index in races(a.races):
        results.append(check(index, a))
        print(json.dumps(results[-1]), flush=True)
    bad = [r['race'] for r in results if not r['ok']]
    print(json.dumps(dict(races=len(results), failed=bad)))
    return bool(bad)


if __name__ == '__main__':
    sys.exit(main())
