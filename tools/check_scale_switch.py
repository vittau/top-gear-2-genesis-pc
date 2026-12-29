#!/usr/bin/env python3
"""Internal resolution changes without a restart (docs/HIGHRES.md, S7).

Each check runs one session that changes the option through the input-script
OPTION directive (the runtime menu's own setter), and fresh sessions launched
at each scale it uses, with the same input. Every presented picture, menus
included, must have the hash of the fresh session of the scale in force, and
guest RAM and WAV must not depend on the scale. No display, no TCP server.

  python3 tools/check_scale_switch.py races     five races at 1x 4x 2x 3x 1x, the
                                                option set in the menus, then
                                                again set inside the races
  python3 tools/check_scale_switch.py states    state loads, window, 2P race
  python3 tools/check_scale_switch.py rewind    rewind inside and into a race
  python3 tools/check_scale_switch.py memory    24 switches, resident memory

Every run takes the shared heavy lock itself, so do not wrap this tool in it.
Outputs hold ROM-derived data: keep them ignored (default build/scale-switch).
"""
import argparse
import fcntl
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time
import tomllib

sys.path.insert(0, str(Path(__file__).resolve().parent))
from regression import MANIFESTS, ROOT, file_sha256, route_lines  # noqa: E402
from tg2_split_race import build_script  # noqa: E402

LOCK = Path.home() / '.cache/tg2-heavy.lock'
RACE_OVER = 'WAIT_RAM16 0xFF01EE 0x2098'    # the V-int target leaves the race


def option(scale):
    return f'OPTION video.internal_resolution {scale - 1}'      # row index


def race_script(races, before=None, during=None):
    """`before[k]` changes the scale ahead of race k, `during[k]` inside it."""
    route = route_lines()
    lines = [route[0]]
    for k in range(races):
        lines += [option(before[k])] if before and k in before else []
        lines += route[1:route.index('HOLD B')] + ['HOLD B', 'WAIT 600']
        lines += [option(during[k])] if during and k in during else []
        # The rivals finish, the race ends by itself and the game returns to
        # the title screen while B walks the result pages.
        lines += [RACE_OVER, f'DUMP_RAM {{out}}/race{k}.ram', 'WAIT 2240', 'RELEASE', 'WAIT 200']
    return lines + ['EXIT 0']


def without_options(lines):
    return [line for line in lines if not line.startswith(option(1)[:-1])]


def run(args, name, lines, scale=1, env=None, video='16:9', watch=None):
    out = args.out.resolve() / name
    out.mkdir(parents=True, exist_ok=True)
    (out / 'settings.ini').write_text(
        f'[meta]\nsettings_version = 2\n[video]\ninternal_scale = {scale}\n')
    script, wav = out / 'run.input', out / 'run.wav'
    script.write_text('\n'.join(line.replace('{out}', str(out)) for line in lines) + '\n')
    e = {k: v for k, v in os.environ.items() if not k.startswith(('TG2_', 'GENESIS_', 'LNG_'))}
    e.update(SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', SDL_RENDER_DRIVER='software',
             SDL_RENDER_VSYNC='0', GENESIS_USER_DIR=str(out) + '/',
             TG2_RACE_60FPS=str(int(not args.stock_rate)), TG2_HIDE_OVERSCAN='1',
             TG2_HUD_MODE='centered', TG2_RACE_SOUND='sfx', **(env or {}))
    cmd = [str(args.exe.resolve()), str(args.rom.resolve()), '--no-launcher', '--widescreen', video,
           '--input-script', str(script), '--measure-runtime', '100000', '--runtime-uncapped',
           '--hash-frames', '1', '--fresh-evidence', '--debug', '--wav', str(wav)]
    with LOCK.open('a') as lock, (out / 'run.log').open('w') as log:
        fcntl.flock(lock, fcntl.LOCK_EX)
        process = subprocess.Popen(cmd, env=e, stdout=log, stderr=subprocess.STDOUT)
        try:
            while process.poll() is None:
                time.sleep(0.05 if watch else 0.5)
                if watch:
                    watch(process.pid, out / 'run.log')
        finally:
            process.kill()
            code = process.wait()
    return collect(out, name, scale, code)


def collect(out, name, scale, code):
    wav = out / 'run.wav'
    text = (out / 'run.log').read_text(errors='replace')
    counts = {f: len(tomllib.loads((out / f).read_text())[s][k]) if (out / f).exists() else None
              for f, (s, k) in MANIFESTS.items()}
    problems = re.findall(r'.*(?:\(rejected\)|\[LOAD\] (?!loaded).*|REJECTED|FAIL|ERROR: Addr).*', text)
    # The adapter logs a new scale before the first picture that uses it.
    pictures, scales = [], [scale]
    for at, frame, w, h, value in re.findall(
            r'render scale (\d)x|\[FBHASH\] frame=(\d+) w=(\d+) h=(\d+) hash=0x([0-9A-Fa-f]+)', text):
        if not at:
            pictures.append((int(frame), int(w), int(h), value, scales[-1]))
        elif int(at) != scales[-1]:
            scales.append(int(at))
    result = dict(name=name, exit=code, manifests=counts, scales=scales, pictures=len(pictures),
                  wav=file_sha256(wav) if wav.exists() else None,
                  ram={p.stem: hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(out.glob('*.ram'))})
    for path in (wav, *out.glob('*.ram')):
        path.unlink(missing_ok=True)
    if code or any(v != 0 for v in counts.values()) or problems or not pictures:
        raise SystemExit(f'{name}: exit {code}, manifests {counts}, {problems[:3]}; see {out}/run.log')
    print(f'{name}: {len(pictures)} pictures, scales {scales}, exit {code}, manifests empty', flush=True)
    return result, pictures


def compare(args, name, lines, expected, dumps=0, also=None, **kw):
    """Switching sessions (`lines`, and optionally `also` with the same input
    and scales) against one fresh session per scale they show."""
    failures, fresh, results, detail = [], {}, [], {}
    for scale in sorted(set(expected)):
        result, fresh[scale] = run(args, f'{name}-fresh-{scale}x', without_options(lines), scale, **kw)
        results.append(result)
    for label, script in (('switched', lines), *((also or {}).items())):
        assert without_options(script) == without_options(lines)
        result, pictures = run(args, f'{name}-{label}', script, expected[0], **kw)
        results.append(result)
        if result['scales'] != expected:
            failures.append(f'{label}: scales {result["scales"]}, expected {expected}')
        detail[label], problems = judge(pictures, fresh)
        failures += [f'{label}: {problem}' for problem in problems]
    for key in ('wav', 'ram'):
        if any(r[key] != results[0][key] for r in results):
            failures.append(f'{key} depends on the scale')
    if len(results[0]['ram']) != dumps:
        failures.append(f'{len(results[0]["ram"])} RAM dumps, expected {dumps}')
    return dict(segments=detail, runs=results), failures


def judge(pictures, fresh):
    """Every picture against the fresh session of the scale in force."""
    failures = []
    segments, previous = [], None
    if any(len(p) != len(pictures) for p in fresh.values()):
        failures.append(f'{len(pictures)} pictures, fresh {[len(p) for p in fresh.values()]}')
    for i, picture in enumerate(pictures):
        frame, w, h, _, scale = picture
        if scale != previous:
            segments.append(dict(scale=scale, first=frame, pictures=0, different=0, sizes=[]))
            previous = scale
        segment = segments[-1]
        segment['pictures'] += 1
        if f'{w}x{h}' not in segment['sizes']:
            segment['sizes'].append(f'{w}x{h}')
        if scale not in fresh or i >= len(fresh[scale]) or fresh[scale][i][:4] != picture[:4]:
            segment.setdefault('first_different', frame)
            segment['different'] += 1
    for segment in segments:
        if segment['different']:
            failures.append(f'{segment["scale"]}x from frame {segment["first"]}: {segment["different"]} '
                            f'pictures differ, the first is {segment["first_different"]}')
    return segments, failures


def check_races(args):
    order = [1, 4, 2, 3, 1]
    # Set inside race k, a value belongs to race k + 1.
    during = race_script(5, during={k: order[k + 1] for k in range(4)})
    return compare(args, 'races', race_script(5, before={k: order[k] for k in range(1, 5)}), order, 5,
                   also={'midrace': during})


def save_states(args):
    """One quickstate at the title screen and one inside a race."""
    title, race = (args.out.resolve() / f'{n}.state' for n in ('title', 'race'))
    route = route_lines()
    run(args, 'save', ['WAIT 500', f'SAVE_STATE {title}', 'WAIT 199'] + route[1:route.index('HOLD B')] +
        ['HOLD B', 'WAIT 700', f'SAVE_STATE {race}', 'WAIT 30', 'EXIT 0'])
    return f'LOAD_STATE {title}', f'LOAD_STATE {race}', (title, race)


def check_states(args):
    title, race, files = save_states(args)
    lines = ['WAIT 300', option(4), 'WAIT 60', race, 'HOLD B', 'WAIT 240',      # menu -> race: 4x
             option(2), 'WAIT 60', race, 'WAIT 120',                            # race -> race: stays 4x
             title, 'WAIT 60', race, 'WAIT 60',                                 # by way of a menu: 2x
             # A 2x race follows the canvas width, window, crop and filter.
             'OPTION mods.widescreen.aspect 2', 'WAIT 30', 'OPTION mods.widescreen.enabled 0', 'WAIT 30',
             'OPTION mods.widescreen.enabled 1', 'WAIT 30', 'OPTION mods.widescreen.aspect 1', 'WAIT 30',
             'OPTION display.window_scale 2', 'WAIT 30', 'OPTION display.fullscreen 1', 'WAIT 30',
             'OPTION display.fullscreen 0', 'WAIT 30', 'OPTION mods.overscan.hidden 0', 'WAIT 30',
             'OPTION mods.overscan.hidden 1', 'WAIT 30', 'OPTION graphics.linear_filter 1', 'WAIT 60',
             option(3), title, 'WAIT 60', race, 'WAIT 120',                     # 3x, filtered
             'OPTION graphics.linear_filter 0', 'WAIT 30',
             option(1), title, 'WAIT 60', race, 'WAIT 120', 'RELEASE',          # back to 1x
             option(4), title, 'WAIT 60']
    split, _ = build_script()
    lines += split.lines[1:-1] + ['WAIT 1200', 'DUMP_RAM {out}/split.ram', 'WAIT 2',
                                  'RELEASE', 'PLAYER 2', 'RELEASE', 'PLAYER 1',
                                  race, 'WAIT 120', 'EXIT 0']                   # 2P -> 1P race: 4x
    try:
        return compare(args, 'states', lines, [1, 4, 2, 3, 1, 4], 1, video='fit')
    finally:
        for path in files:
            path.unlink(missing_ok=True)


def check_rewind(args):
    """The option changes inside a 1x race. Rewinding within that race keeps
    1x; rewinding from the results back into it is a race start and takes 4x."""
    lines = race_script(1, during={0: 4})
    return compare(args, 'rewind', lines, [1, 4], 1,
                   # The self-test tick is never reached; it only arms the probe.
                   env={'GENESIS_RB_SELFTEST': '999999', 'GENESIS_RB_REWIND_TEST': str(args.rewind_at)})


def check_memory(args):
    title, race, files = save_states(args)
    order, lines = [4, 1, 2, 3] * 6, ['WAIT 300']
    for scale in order:
        lines += [option(scale), title, 'WAIT 30', race, 'WAIT 150']
    curves, runs = {}, []

    def watch(pid, log):
        done = log.read_text(errors='replace').count('LOAD_STATE requested') // 2
        rss = subprocess.run(['ps', '-o', 'rss=', '-p', str(pid)], capture_output=True, text=True).stdout
        if rss.strip():
            samples.setdefault(done, []).append(int(rss))
    try:
        # The same loads at a fixed 4x are the control: what they retain is
        # not the switch's doing.
        for name, script, scale in (('memory-fixed-4x', without_options(lines), 4), ('memory', lines, 1)):
            samples = {}
            runs.append(run(args, name, script + ['EXIT 0'], scale, watch=watch)[0])
            curves[name] = [max(samples[k]) for k in sorted(samples) if k]
    finally:
        for path in files:
            path.unlink(missing_ok=True)
    failures = [] if runs[1]['scales'] == [1] + order else [f'scales {runs[1]["scales"]}']
    # The first round allocates the 4x canvas; compare whole later rounds.
    growth = {name: max(c[-4:]) - max(c[4:8]) for name, c in curves.items()}
    if growth['memory'] > growth['memory-fixed-4x'] + 512:
        failures.append(f'peak RSS growth in KiB: {growth}')
    return dict(switches=len(order), rss_kib=curves, growth_kib=growth, runs=runs), failures


def main():
    checks = dict(races=check_races, states=check_states,
                  rewind=check_rewind, memory=check_memory)
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('check', choices=checks)
    p.add_argument('--exe', type=Path, default=ROOT / 'build/TG2Recomp')
    p.add_argument('--rom', type=Path, default=Path.home() / 'roms/genesis/tg2.bin')
    p.add_argument('--out', type=Path, default=ROOT / 'build/scale-switch')
    p.add_argument('--stock-rate', action='store_true', help='60 fps races off')
    p.add_argument('--rewind-at', type=int, default=13608,
                   help='tick of the first of three rewinds; the second must fall just after the race')
    args = p.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    detail, failures = checks[args.check](args)
    summary = dict(check=args.check, ok=not failures, failures=failures, **detail)
    (args.out / f'{args.check}.json').write_text(json.dumps(summary, indent=2) + '\n')
    shown = {k: v for k, v in summary.items() if k != 'runs'}
    print(json.dumps(shown, indent=1))
    return int(bool(failures))


if __name__ == '__main__':
    sys.exit(main())
