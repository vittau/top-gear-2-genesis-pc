#!/usr/bin/env python3
"""Check that 60 fps pictures draw every roadside object in its own place.

The renderer's trace build writes TG2_PAIR_LOG (game/tg2_video_pairs.c): for
each synthesized picture, every sprite against the two real positions of the
object it belongs to, named by its entry in the track's object list.

  record  drive a track once, headless: saves race.state and route.json
  run     replay it with one set of options, and report
  report  read an existing log again

  python3 tools/tg2_pair_check.py record --track canada --out build/pair/canada
  python3 tools/tg2_pair_check.py run --route build/pair/canada --scale 4
  python3 tools/tg2_pair_check.py report build/pair/canada/run/pairs.csv

Run `record` and `run` under the heavy lock. Everything they write comes from
the ROM: keep it in the ignored build directory. `run` and `report` exit with 1
when a visible sprite was drawn outside its object's path, or not displayed.
`run --route FILE.input --frames N` checks a whole input script instead, such
as the regression route.
"""
import argparse
from collections import Counter, defaultdict
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from tg2_runner import BUTTON_ORDER, KEYS, Runner, manifest_counts  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
LAYERS = {'S': 'native sprites', 'M': 'margin pieces', 'A': 'N x actors'}


def record(args):
    from check_highres import TRACKS, enter_race_password
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    info = TRACKS[args.track]
    r = Runner(port=args.port, out=out, exe=args.exe, rom=args.rom, max_frames=400000,
               env_extra={'TG2_HIGHRES_SCALE': '1', 'TG2_RACE_60FPS': '0'}, extra_args=['--turbo'])
    state, route, trace = out / 'race.state', [], []
    r.start()
    try:
        enter_race_password(r, args.port, out, info['country'], info['stage'], info.get('slot', 0))
        state.unlink(missing_ok=True)
        r.command('save_state', path=str(state))
        r.wait_frame(r.frame() + 30)
        load = r.frame()
        r.command('load_state', path=str(state))
        r.wait_frame(load + 10)
        previous, pad = None, 0
        while (rel := r.frame() - load) < args.frames:
            now = r.step(pad)
            lat = now.lat_units
            u = -lat - 4.0 * (0 if previous is None else lat - previous)
            previous = lat
            pad = KEYS['B'] | (KEYS['RIGHT'] if u > 9 else KEYS['LEFT'] if u < -9 else 0)
            if any(at <= rel < at + 20 for at in args.nitro):
                pad |= KEYS['C']
            if not route or route[-1]['keys'] != f'{pad:02X}':
                route.append(dict(frame=now.frame - load + 1, keys=f'{pad:02X}'))
            trace.append([now.frame - load, now.speed, round(lat, 1), now.lap])
    finally:
        code = r.stop()
    (out / 'route.json').write_text(json.dumps(dict(track=args.track, frames=args.frames, route=route)) + '\n')
    (out / 'trace.json').write_text(json.dumps(trace) + '\n')
    print(json.dumps(dict(track=args.track, exit=code, inputs=len(route), top_speed=max(t[1] for t in trace),
                          widest=max(abs(t[2]) for t in trace), laps=sorted({t[3] for t in trace}))))
    return code


def action(keys, frame, out):
    if keys is None:
        return [f'SCREENSHOT {out / f"f{frame:05d}.png"}']
    if keys == 'end':
        return [f'DUMP_RAM {out / "end.ram"}']
    if ' ' in keys:                                 # any other script line
        return [keys]
    return ['RELEASE'] + [f'HOLD {b}' for i, b in enumerate(BUTTON_ORDER) if int(keys, 16) & 1 << i]


def script_with(script, actions, out):
    """Put the photographs into a complete script, at its own frame numbers."""
    lines, frame, pending = [], 1, sorted(at for at, _ in actions)
    for line in script:
        if not line.startswith('WAIT '):
            lines += [line] if not line.startswith('EXIT') else []
            continue
        end = frame + int(line.split()[1])
        while pending and pending[0] < end:
            at = pending.pop(0)
            lines += [f'WAIT {at - frame}'] * (at > frame) + action(None, at, out)
            frame = at
        lines += [f'WAIT {end - frame}'] * (end > frame)
        frame = end
    return lines, frame


def file_digest(path):
    digest = hashlib.sha256()
    with path.open('rb') as f:
        while part := f.read(1 << 20):
            digest.update(part)
    return digest.hexdigest()[:16]


def run(args):
    source = args.route.resolve()
    name = args.name or f'{args.widescreen.replace(":", "x")}-{args.scale}x' + ('' if args.race60 else '-stock')
    if source.is_file():
        data, start, script, source = dict(route=[], frames=args.frames), 0, source.read_text().splitlines(), source.parent
    else:
        data, start = json.loads((source / 'route.json').read_text()), 120
        script = [f'WAIT {start - 1}', f'LOAD_STATE {source / "race.state"}']
    out = source / name
    out.mkdir(parents=True, exist_ok=True)
    length = args.frames or data['frames']
    actions = [(e['frame'], e['keys']) for e in data['route']] + [(at, None) for at in args.shots]
    if start:
        actions.append((length - 1, 'end'))
    lines, previous = script_with(script, actions, out) if not start else (script, 0)
    for frame, keys in sorted((a for a in actions if start and a[0] < length), key=lambda a: a[0]):
        if frame > previous:
            lines.append(f'WAIT {frame - previous}')
            previous = frame
        lines += action(keys, frame, out)
    lines.append('WAIT 100000')
    (out / 'route.input').write_text('\n'.join(lines) + '\n')
    (out / 'settings.ini').write_text('[meta]\nsettings_version = 2\n' + '[video]\nlinear_filter = 1\n' * args.linear)
    env = {k: v for k, v in os.environ.items() if not k.startswith(('TG2_', 'GENESIS_'))}
    env.update(SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', SDL_RENDER_DRIVER='software',
               SDL_RENDER_VSYNC='0', GENESIS_USER_DIR=f'{out}/', TG2_RACE_60FPS=str(int(args.race60)),
               TG2_HIGHRES_SCALE=str(args.scale), TG2_PAIR_LOG=str(out / 'pairs.csv'))
    env.update(e.split('=', 1) for e in args.env)
    command = [str(args.exe.resolve()), str(args.rom.resolve()), '--no-launcher', '--widescreen', args.widescreen,
               '--input-script', str(out / 'route.input'), '--hash-frames', str(args.hash_frames), '--fresh-evidence',
               '--measure-runtime', str(start + length), '--runtime-uncapped'] + ['--wav', str(out / 'run.wav')] * args.wav
    with (out / 'run.log').open('w') as log:
        code = subprocess.run(command, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=900).returncode
    text = (out / 'run.log').read_text(errors='replace')
    hashes = re.findall(r'\[FBHASH\] frame=(\d+).*?hash=0x([0-9A-Fa-f]+)', text)
    (out / 'hashes.txt').write_text(''.join(f'{f} {h}\n' for f, h in hashes))
    print(json.dumps(dict(run=f'{source.name}/{name}', exit=code, manifests=manifest_counts(out), hashes=len(hashes),
                          digest=hashlib.sha256((out / 'hashes.txt').read_bytes()).hexdigest()[:16],
                          ram=hashlib.sha256((out / 'end.ram').read_bytes()).hexdigest()[:16] if start else None,
                          **({'wav': file_digest(out / 'run.wav')} if args.wav else {}))))
    return code or (report(out / 'pairs.csv', args.list) if args.race60 else 0)


def speed(path, listed=0):
    """How evenly the drawn race moves: every drawn position is looked up in the
    physics' own record of it, V-int by V-int, which gives the moment it shows.
    From one shown frame to the next that moment must advance by as many V-ints."""
    vint, built, drawn, sky, objects, frames, parts = {}, {}, {}, {}, {}, {}, {}
    facts = Counter()
    for line in path.open():
        f = line.rstrip('\n').split(',')
        if f[0] == 'V':
            vint[int(f[1])] = dict(late=f[2] == '1', view=int(f[3]), heading=int(f[4]), cars=list(map(int, f[5:])))
        elif f[0] == 'S':
            built[int(f[1])] = dict(sampled=int(f[2]), view=int(f[4]), heading=int(f[5]), cars=list(map(int, f[6:])))
        elif f[0] == 'T':
            drawn[int(f[1])] = (int(f[2]), int(f[3]), int(f[4]) / int(f[5]))
        elif f[0] == 'K':
            sky[int(f[1])] = (int(f[3]), int(f[4]), int(f[5]) / int(f[6]))
            facts['sky scroll not that of the picture'] += f[-1] == '1' and len(f) == 11
        elif f[0] == 'C':
            frames[int(f[1])] = int(f[2])
        elif f[0] == 'O' and int(f[1]) in frames:
            objects[frames[int(f[1])], f[2], f[3]] = (int(f[4]), int(f[5]))
        elif f[0] == 'D' and f[7] == '1':       # where the object stands
            parts.setdefault(int(f[1]), []).append(((f[2], f[3]), (int(f[5]), int(f[6]))))

    def moment(series, value, near):
        """When the physics had this value, searched around V-int `near`."""
        for at in range(near - 14, near + 15):
            a, b = series.get(at), series.get(at + 1)
            if a is not None and b is not None and a <= value <= b:
                still = a == b or (value == b and series.get(at + 2) == b)
                return None if still else at + (value - a) / (b - a)
        return None

    def lerp(pair, key, i=None):
        a, b = (built[s][key] if i is None else built[s][key][i] for s in pair[:2])
        return a + (b - a) * pair[2]

    views = {at: v['view'] for at, v in vint.items()}
    count = min((len(v['cars']) for v in vint.values()), default=0)
    cars = [{at: v['cars'][i] for at, v in vint.items()} for i in range(count)]
    order = sorted(built)
    for serial in order:
        b, at = built[serial], vint.get(built[serial]['sampled'])
        if at:
            facts['pictures'] += 1
            facts['view not of the sampled V-int'] += b['view'] != at['view']
            facts['a car not of the sampled V-int'] += b['cars'][:count] != at['cars'][:count]
        before = built.get(serial - 1)
        after = before and vint.get(before['sampled'] + 1)
        if after:
            facts['sky not of the previous picture'] += b['heading'] != after['heading']
    facts['picture time not that of its scene'] = sum(s in built and built[s]['sampled'] != at for at, s in frames.items())
    gaps = Counter(built[b]['sampled'] - built[a]['sampled'] for a, b in zip(order, order[1:]))
    times = {name: {} for name in ('view', 'car', 'object', 'sky')}
    for at, pair in drawn.items():
        if pair[0] not in built or pair[1] not in built:
            continue
        start, end = built[pair[0]]['sampled'], built[pair[1]]['sampled']
        times['view'][at] = moment(views, lerp(pair, 'view'), start)
        near = min(range(count), key=lambda i: abs(built[pair[0]]['cars'][i] - built[pair[0]]['view']), default=None)
        if near is not None:
            times['car'][at] = near, moment(cars[near], lerp(pair, 'cars', near), start)
        # A roadside object by its pixels: the one that moves furthest. Half a
        # pixel of rounding is 0.03 V-int or less over 45 pixels.
        best = 44
        for key, (x, y) in parts.get(at, []):
            a, b = objects.get((pair[0], *key)), objects.get((pair[1], *key))
            for i, value in enumerate((x, y)):
                if a and b and abs(b[i] - a[i]) > best:
                    best = abs(b[i] - a[i])
                    times['object'][at] = start + (value - a[i]) / (b[i] - a[i]) * (end - start)
        if pair[2] in (0, 1):
            times['object'][at] = [start, end][int(pair[2])]
    for at, (a, b, part) in sky.items():
        if a - 1 in built and b - 1 in built:
            start, end = built[a - 1]['sampled'], built[b - 1]['sampled']
            times['sky'][at] = start + (end - start) * part
    def unsteady(at):
        """The physics itself changed speed inside the pictures around `at`."""
        ends = [built[s]['sampled'] for f in (at, at - 1) for s in drawn.get(f, ())[:2] if s in built]
        steps = [views[i + 1] - views[i] for i in range(min(ends, default=0), max(ends, default=0))
                 if i in views and i + 1 in views]
        return bool(steps) and max(steps) - min(steps) > .1 * max(steps)

    result, bad = dict(facts=dict(facts), build_gaps=dict(sorted(gaps.items()))), 0
    for name, series in times.items():
        ratios, behind, off = [], Counter(), []
        shown = sorted(series)
        for a, b in zip(shown, shown[1:]):
            x, y = series[a], series[b]
            if name == 'car':
                if x[0] != y[0]:
                    continue
                x, y = x[1], y[1]
            if x is None or y is None or b - a > 7:
                continue
            ratios.append((y - x) / (b - a))
            behind[round(b - y, 1)] += 1
            if abs(ratios[-1] - 1) > .1:
                off.append((b, round(ratios[-1], 2)))
        ratios.sort()
        if ratios:
            result[name] = dict(steps=len(ratios), off_by_10_percent=len(off), slowest=round(ratios[0], 2),
                                fastest=round(ratios[-1], 2),
                                steps_by_speed={f'{a}-{b}': sum(a <= r < b for r in ratios) for a, b in
                                                ((-99, .75), (.75, .9), (.9, 1.1), (1.1, 1.25), (1.25, 99))}, vints_behind=dict(sorted(behind.items())))
            if name == 'view':
                result[name]['off_while_the_physics_changed_speed'] = sum(unsteady(at) for at, _ in off)
            if listed:
                result[name]['off'] = off[:listed]
            bad += len(off)
    print(json.dumps(result))
    return int(bad > 0)


def report(path, listed=0):
    totals, visible, kinds, pictures = defaultdict(Counter), Counter(), Counter(), defaultdict(set)
    counts, errors, last_serial, cut = Counter(), [], 0, set()
    for line in path.open():
        f = line.rstrip('\n').split(',')
        if f[0] == 'P':
            counts['synthesized'] += 1
            for i, layer in enumerate(LAYERS):
                for j, key in enumerate(('checked', 'off path', 'moved', 'held')):
                    totals[layer][key] += int(f[6 + i * 4 + j])
        elif f[0] == 'C':
            _, serial, _, same, _, _, tiles = map(int, f[1:])
            counts['pictures'] += 1
            counts['no scene'] += not serial
            counts['scene not newer'] += bool(serial and serial <= last_serial)
            counts['several scenes with this SAT'] += same > 1
            counts['tiles changed since last picture'] += bool(tiles)
            last_serial = serial or last_serial
        elif f[0] == 'R':
            counts['SAT or tiles changed inside a picture'] += 1
        elif f[0] == 'H':
            car = f[2] == '00'
            where = 'crossing the native edge' if f[7] == '1' else 'inside the native 256'
            counts[f'{"car" if car else "scenery"} sprites not displayed, {where} ({f[9]})'] += 1
            if not car:
                cut.add(int(f[1]))
                errors.append((int(f[8]), line.strip()))
        elif f[0] == 'X':
            counts['projection overflow'] += 1
            counts['projection overflow, drawn in the native 256'] += -32 < int(f[7]) < 256
            counts['projection overflow, drawn within 16:9'] += -104 < int(f[7]) < 328
        elif f[0] == 'E' and f[19] == '1':
            size = max(int(f[17]), int(f[18]))
            visible[f[1]] += 1
            visible[f[1] + ' max px'] = max(visible[f[1] + ' max px'], size)
            kinds[f[7]] += 1
            pictures[f[1]].add(int(f[2]))
            errors.append((size, line.strip()))
    counts['pictures with scenery not displayed'] = len(cut)
    result = dict(counts=dict(counts), layers={LAYERS[k]: dict(v) for k, v in totals.items()},
                  visible_errors={LAYERS[k]: dict(sprites=visible[k], pictures=len(pictures[k]),
                                                  worst_px=visible[k + ' max px']) for k in LAYERS},
                  kinds=dict(kinds.most_common()))
    print(json.dumps(result, indent=1))
    for _, line in sorted(errors, reverse=True)[:listed]:
        print(line)
    path.with_suffix('.json').write_text(json.dumps(result, indent=1) + '\n')
    return int(bool(errors))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest='command', required=True)
    a = sub.add_parser('record')
    a.add_argument('--track', required=True, help='a name from tools/check_highres.py, e.g. canada or country-09')
    a.add_argument('--out', type=Path, required=True)
    a.add_argument('--frames', type=int, default=3000)
    a.add_argument('--nitro', type=int, nargs='*', default=[500, 1200, 1900])
    a.add_argument('--port', type=int, default=4760)
    b = sub.add_parser('run')
    b.add_argument('--route', type=Path, required=True, help='a recorded directory, or an input script')
    b.add_argument('--widescreen', default='16:9')
    b.add_argument('--scale', type=int, default=1, choices=range(1, 5))
    b.add_argument('--race60', type=int, default=1, choices=(0, 1))
    b.add_argument('--frames', type=int, default=0)
    b.add_argument('--hash-frames', type=int, default=1)
    b.add_argument('--shots', type=int, nargs='*', default=[], help='route frames to photograph')
    b.add_argument('--linear', action='store_true', help='with the linear filter')
    b.add_argument('--wav', action='store_true', help='also record the sound and print its digest')
    b.add_argument('--name')
    b.add_argument('--env', nargs='*', default=[], metavar='NAME=VALUE')
    b.add_argument('--list', type=int, default=0, help='print the N largest errors')
    for s in (a, b):
        s.add_argument('--exe', type=Path, default=ROOT / 'build/TG2Recomp')
        s.add_argument('--rom', type=Path, default=Path.home() / 'roms/genesis/tg2.bin')
    c = sub.add_parser('speed')
    c.add_argument('log', type=Path)
    c.add_argument('--list', type=int, default=0)
    c = sub.add_parser('report')
    c.add_argument('log', type=Path)
    c.add_argument('--list', type=int, default=0)
    args = p.parse_args()
    if args.command in ('report', 'speed'):
        return {'report': report, 'speed': speed}[args.command](args.log, args.list)
    return {'record': record, 'run': run}[args.command](args)


if __name__ == '__main__':
    sys.exit(main())
