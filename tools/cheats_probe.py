#!/usr/bin/env python3
"""Prove the CHEATS page end to end, headless.

Boots the native build with SDL's dummy drivers, opens the runtime menu on its
CHEATS section through the dev TCP command, drives the rows the way a player
would (D-pad + accept), applies a cheat with its confirming second press, and
then reads the guest WRAM back:

  * every address the cartridge's password loader writes ($FF16BE, $FF2420,
    $FF1B84, $FF1B5E..$FF1B66, $FF1FDC, $FF1FB6..$FF1FBE) and the race
    descriptor at $FF241C, compared with the ROM table;
  * the password the page generated, printed to the game log, compared with
    tools/tg2_password.py;
  * the two-player flag at $FF189E, which the page must leave alone.

During a race APPLY CHEAT must arm the next load and leave WRAM unchanged.
The countdown case uses the TCP arm command to fit the short pre-GO window.

  python3 tools/cheats_probe.py                 # menu apply
  python3 tools/cheats_probe.py --race          # live 1P
  python3 tools/cheats_probe.py --countdown     # player-started 1P before GO
  python3 tools/cheats_probe.py --two-player    # live split screen
  python3 tools/cheats_probe.py --start         # menu apply through race load

Needs no third-party modules. The ROM is read for the descriptor table only.
"""
from __future__ import annotations

import argparse
import importlib.util
import json
import os
import re
import socket
import struct
import subprocess
import time
from pathlib import Path

from tg2_both_route import route_steps, script_text
from tg2_split_screen import build_script

ROOT = Path(__file__).resolve().parents[1]

# Guest addresses (docs/RAM_MAP.md, loader $023B50).
RAM_RACE_INDEX = 0xFF16BE
RAM_RACE_DESC = 0xFF241C
RAM_TWO_PLAYERS = 0xFF189E
RAM_DIFFICULTY = 0xFF2420
RAM_MONEY_P1 = 0xFF1B84
RAM_MONEY_P2 = 0xFF1FDC
RAM_PARTS_P1 = 0xFF1B5E
RAM_PARTS_P2 = 0xFF1FB6
ROM_RACE_TABLE = 0x1B8E8


# Leave time to apply on the title screen before testing the next load.
START_ROUTE = """\
WAIT 12000
PRESS START 8
WAIT 900
PRESS START 8
WAIT 1200
PRESS START 8
WAIT 1200
PRESS START 8
WAIT 1200
PRESS START 8
WAIT 2000
"""


def load_codec():
    """The Python reference codec, from the tools directory."""
    spec = importlib.util.spec_from_file_location(
        'tg2_password', ROOT / 'tools' / 'tg2_password.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def command(port, name, **kw):
    with socket.create_connection(('127.0.0.1', port), timeout=5) as s:
        s.sendall((json.dumps(dict(cmd=name, id=1, **kw)) + '\n').encode())
        return json.loads(s.makefile().readline())


def read_memory(port, addr, size):
    reply = command(port, 'read_memory', addr=f'0x{addr:06X}', size=size)
    if not reply.get('ok'):
        raise RuntimeError(f'read_memory {addr:#x}: {reply}')
    return bytes.fromhex(reply['hex'])


def wait_server(port, proc, timeout):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if proc.poll() is not None:
            raise RuntimeError('the emulator exited before the TCP server appeared')
        try:
            command(port, 'ping')
            return
        except OSError:
            time.sleep(0.1)
    raise TimeoutError('TCP debug server never became reachable')


def wait_frames(port, current, count, timeout=180):
    deadline = time.monotonic() + timeout
    target = current + count
    while time.monotonic() < deadline:
        try:
            frame = command(port, 'frame_info')['current_frame']
        except OSError:
            time.sleep(0.05)
            continue
        if frame >= target:
            return frame
        time.sleep(0.02)
    raise TimeoutError(f'{count} frames did not elapse')


def race_state(port):
    return dict(vector=read_memory(port, 0xFF01EC, 4).hex(),
                two_players=int.from_bytes(read_memory(port, RAM_TWO_PLAYERS, 2), 'big'),
                phase=int.from_bytes(read_memory(port, 0xFF1866, 2), 'big', signed=True),
                fade=int.from_bytes(read_memory(port, 0xFF22FA, 2), 'big'))


def matches_race(state, mode):
    return (state['vector'] in ('00004714', '000049cc')
            and state['two_players'] == int(mode == 'two-player')
            and (state['phase'] < 0 if mode == 'countdown' else state['phase'] > 0)
            and state['fade'] == 0)


def wait_race(port, mode, timeout):
    deadline = time.monotonic() + timeout
    wait_frames(port, 0, 3000 if mode == 'two-player' else 1400, timeout)
    while True:
        state = race_state(port)
        frame = command(port, 'frame_info')['current_frame']
        if matches_race(state, mode):
            return frame
        if frame >= 7500 or time.monotonic() >= deadline:
            break
        time.sleep(0.01)
    raise TimeoutError(f'route missed {mode} at frame {frame}: {state}')


def press(port, button, hold=8):
    """Hold a virtual controller button for `hold` frames, as a player would."""
    command(port, 'virtual_pad', attach=1, button=button, held=1)
    wait_frames(port, command(port, 'frame_info')['current_frame'], hold)
    command(port, 'virtual_pad', attach=1, button=button, held=0)
    wait_frames(port, command(port, 'frame_info')['current_frame'], 8)


def rows(port):
    return command(port, 'ui_rows')['rows']


def selected_row(port):
    for index, row in enumerate(rows(port)):
        if row['selected']:
            return index, row
    return None, None


def move_to(port, label):
    """Walk the open page with the D-pad until `label` is the selected row."""
    for _ in range(40):
        index, row = selected_row(port)
        if row is not None and row['label'] == label:
            return row
        target = next((i for i, r in enumerate(rows(port))
                       if r['label'] == label), None)
        if target is None:
            raise RuntimeError(f'row {label!r} is not on the page: '
                               f'{[r["label"] for r in rows(port)]}')
        command(port, 'tg2_ui', action='down' if target > index else 'up')
        time.sleep(0.25)
    raise RuntimeError(f'could not reach row {label!r}')


def step_row(port, label, presses):
    """Select `label` and press RIGHT `presses` times, as a player would."""
    row = move_to(port, label)
    value = row['value']
    for _ in range(presses):
        command(port, 'tg2_ui', action='right')
        time.sleep(0.25)
    _, now = selected_row(port)
    return value, now['value'] if now else None


def snapshot(port):
    """Read every address the apply touches, plus the untouched 1P/2P flag."""
    return dict(
        race_index=read_memory(port, RAM_RACE_INDEX, 2).hex().upper(),
        race_desc=read_memory(port, RAM_RACE_DESC, 4).hex().upper(),
        two_players=read_memory(port, RAM_TWO_PLAYERS, 2).hex().upper(),
        difficulty=read_memory(port, RAM_DIFFICULTY, 2).hex().upper(),
        money_p1=read_memory(port, RAM_MONEY_P1, 2).hex().upper(),
        money_p2=read_memory(port, RAM_MONEY_P2, 2).hex().upper(),
        parts_p1=read_memory(port, RAM_PARTS_P1, 9).hex().upper(),
        parts_p2=read_memory(port, RAM_PARTS_P2, 9).hex().upper(),
    )


def expected_state(codec, rom, country, slot, stage, money, money2, parts,
                   paint, paint2):
    fields = dict(country=country, stage=stage, money=money, field30=money2,
                  u52=paint, u54=paint2)
    for name in ('u32', 'u36', 'u3a', 'u3e', 'u42', 'u46', 'u4a', 'u4e',
                 'u34', 'u38', 'u3c', 'u40', 'u44', 'u48', 'u4c', 'u50'):
        fields[name] = parts
    record = codec.encode(**fields)
    index = country * 4 + slot
    descriptor = struct.unpack_from('>I', rom, ROM_RACE_TABLE + index * 4)[0]
    return dict(
        password=record['symbols'],
        race_index=f'{index:04X}',
        race_desc=f'{descriptor:08X}',
        difficulty=f'{stage:04X}',
        money_p1=f'{money:04X}',
        money_p2=f'{money2:04X}',
        parts_p1=f'{parts:02X}{parts:02X}{parts:02X}{parts:02X}{parts:02X}'
                 f'{parts:02X}{parts:02X}{parts:02X}{paint:02X}',
        parts_p2=f'{parts:02X}{parts:02X}{parts:02X}{parts:02X}{parts:02X}'
                 f'{parts:02X}{parts:02X}{parts:02X}{paint2:02X}',
    )


def main():
    p = argparse.ArgumentParser(description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--exe', type=Path, default=ROOT / 'build/TG2Recomp')
    p.add_argument('--rom', type=Path, default=Path.home() / 'roms/genesis/tg2.bin')
    p.add_argument('--out', type=Path, default=ROOT / 'build/cheats')
    p.add_argument('--port', type=int, default=4470)
    group = p.add_mutually_exclusive_group()
    for mode, description in [('race', 'live 1P race'), ('countdown', '1P countdown'),
                              ('two-player', 'live 2P race')]:
        group.add_argument('--' + mode, dest='race', action='store_const', const=mode,
                           help=f'prove APPLY CHEAT only arms during a {description}')
    group.add_argument('--start', action='store_true',
                       help='apply on the title screen, then let the scripted '
                            'route start a race: it must load the chosen one')
    p.add_argument('--timeout', type=int, default=300)
    p.add_argument('--country', type=int, default=5, help='draft country (0-15)')
    p.add_argument('--slot', type=int, default=1, help='draft race slot (0-3)')
    a = p.parse_args()
    a.exe, a.out = a.exe.resolve(), a.out.resolve()
    a.out.mkdir(parents=True, exist_ok=True)
    for stale in a.out.glob('*.png'):
        stale.unlink()

    codec = load_codec()
    rom = a.rom.read_bytes()

    user_dir = a.out / 'user'
    user_dir.mkdir(exist_ok=True)
    (user_dir / 'debug.ini').touch()
    env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy',
               SDL_RENDER_DRIVER='software',
               GENESIS_USER_DIR=str(user_dir) + '/')
    env.pop('APPIMAGE', None)
    argv = [str(a.exe), str(a.rom), '--no-launcher', '--port', str(a.port),
            '--turbo']
    if a.race or a.start:
        route = a.out / ('race.input' if a.race else 'start.input')
        if a.race == 'two-player':
            script, _ = build_script(press_count=4, unpause_at=(3700,))
            route.write_text(script.text())
        elif a.race:
            route.write_text(script_text(route_steps('sfx', 'B', 'direct')))
        else:
            route.write_text(START_ROUTE)
        argv += ['--input-script', str(route),
                 '--max-frames', '8000' if a.race else '20000']
    else:
        argv += ['--max-frames', '5000']
    log_path = a.out / 'game.log'
    log = log_path.open('w')
    proc = subprocess.Popen(argv, cwd=a.exe.parent, env=env,
                            stdout=subprocess.DEVNULL, stderr=log)
    report = dict(exe=str(a.exe), race=bool(a.race),
                  mode=a.race or ('start' if a.start else 'apply'))
    try:
        wait_server(a.port, proc, 30)
        frame = command(a.port, 'frame_info')['current_frame']
        if a.race:
            frame = wait_race(a.port, a.race, a.timeout)
        else:
            frame = wait_frames(a.port, frame, 400)
        report['frame'] = frame

        # A realistic window, so the presented capture shows the page as a
        # player sees it on a desktop or TV instead of the 320x224 framebuffer.
        command(a.port, 'video_configure', mode='fit',
                window_width=1280, window_height=800)
        command(a.port, 'ui_open', section='CHEATS')
        time.sleep(0.5)
        report['rows_initial'] = [r['label'] for r in rows(a.port)]
        command(a.port, 'screenshot', path=str(a.out / 'cheats-page.png'),
                presented=1)

        if a.race:
            if a.race != 'countdown':
                for label in ('Country', 'Race', 'Difficulty', 'Money P1', 'Money P2',
                              'Paint P1', 'Paint P2'):
                    step_row(a.port, label, 1)
                move_to(a.port, 'APPLY CHEAT')
                command(a.port, 'tg2_ui', action='accept')
                time.sleep(0.6)

            before = snapshot(a.port)
            report['state'] = race_state(a.port)
            if a.race == 'countdown':
                # Navigating every row can outlast the countdown. This command
                # calls the same apply() as the confirming press.
                command(a.port, 'tg2_cheats', action='arm', country=1, slot=1,
                        stage=1, money=100, money2=100, parts=3, paint=1, paint2=2)
            else:
                command(a.port, 'tg2_ui', action='accept')
                time.sleep(0.6)
            report['state_after'] = race_state(a.port)
            after = snapshot(a.port)
            for key in ('state', 'state_after'):
                if not matches_race(report[key], a.race):
                    raise RuntimeError(f'APPLY outside {a.race}: {key}={report[key]}')
            command(a.port, 'screenshot', path=str(a.out / 'cheats-armed.png'))
            report['before'] = before
            report['after'] = after
            report['armed_only'] = before == after
            log.flush()
            text = log_path.read_text(errors='replace')
            report['log_armed'] = 'cheat armed' in text
            report['log_installed'] = 'installed at race load' in text
            # Arming during a race must not touch the race in progress; the
            # install belongs to the next race load, not this one.
            ok = before == after and report['log_armed'] \
                and not report['log_installed']
            report['ok'] = ok
        else:
            changes = []
            # Germany (5), race 2 (Bavaria), Championship, max money, all
            # parts at level 3, stock red/blue paints.
            for label, presses in (('Country', a.country), ('Race', a.slot),
                                   ('Difficulty', 2), ('Money P1', 5),
                                   ('Money P2', 5), ('Car parts', 0)):
                was, now = step_row(a.port, label, presses)
                changes.append(dict(row=label, was=was, now=now))
            report['changes'] = changes
            report['rows_configured'] = [r['label'] for r in rows(a.port)]

            move_to(a.port, 'APPLY CHEAT')
            command(a.port, 'screenshot', path=str(a.out / 'cheats-apply-row.png'),
                    presented=1)
            command(a.port, 'tg2_ui', action='accept')
            time.sleep(0.4)
            report['rows_after_first_press'] = [r['label'] for r in rows(a.port)]
            command(a.port, 'tg2_ui', action='accept')
            time.sleep(0.8)
            command(a.port, 'screenshot', path=str(a.out / 'cheats-applied.png'),
                    presented=1)

            applied = snapshot(a.port)
            want = expected_state(codec, rom, country=a.country, slot=a.slot, stage=2,
                                  money=1023, money2=1023, parts=3, paint=0,
                                  paint2=1)
            report['applied'] = applied
            report['expected'] = {k: v for k, v in want.items() if k != 'password'}

            log.flush()
            text = log_path.read_text(errors='replace')
            match = re.search(r'cheat armed:.*password (\S+)', text)
            report['log_password'] = match.group(1) if match else None
            report['expected_password'] = want['password']

            checks = {key: applied[key] == want[key] for key in want
                      if key != 'password'}
            checks['password'] = report['log_password'] == want['password']
            checks['two_players_untouched'] = applied['two_players'] == '0000'
            report['checks'] = checks

            if a.start:
                # Let the route press START. A race picture then proves the
                # game loaded a race; the state must be the chosen one, not
                # what the new-game path would have created.
                command(a.port, 'tg2_ui', action='back')
                time.sleep(0.3)
                command(a.port, 'tg2_ui', action='back')
                text_before = len(re.findall(
                    r'picture \d+x200', log_path.read_text(errors='replace')))
                deadline = time.monotonic() + a.timeout
                while time.monotonic() < deadline:
                    text = log_path.read_text(errors='replace')
                    if len(re.findall(r'picture \d+x200', text)) > text_before:
                        break
                    time.sleep(0.2)
                else:
                    raise TimeoutError('the route never presented a race picture')
                wait_frames(a.port, command(a.port, 'frame_info')['current_frame'], 240)
                command(a.port, 'screenshot', path=str(a.out / 'cheats-race.png'),
                        presented=1)
                load = snapshot(a.port)
                report['race_load'] = load
                installed = 'cheat installed at race load' in \
                    log_path.read_text(errors='replace')
                reached = dict(
                    installed=installed,
                    race_index=load['race_index'] == want['race_index'],
                    race_desc=load['race_desc'] == want['race_desc'],
                    difficulty=load['difficulty'] == want['difficulty'],
                    money=load['money_p1'] == want['money_p1'],
                    money2=load['money_p2'] == want['money_p2'],
                    parts=load['parts_p1'] == want['parts_p1'],
                    paints=load['parts_p2'] == want['parts_p2'],
                )
                report['reached'] = reached
                checks.update({'reached_' + k: v for k, v in reached.items()})

            report['ok'] = all(checks.values())

        report['stderr_tail'] = log_path.read_text(errors='replace').splitlines()[-15:]
        (a.out / 'summary.json').write_text(json.dumps(report, indent=2) + '\n')
        print(json.dumps({k: v for k, v in report.items()
                          if k in ('mode', 'ok', 'checks', 'state', 'state_after',
                                   'armed_only',
                                   'log_armed', 'log_installed',
                                   'log_password', 'expected_password',
                                   'applied', 'expected')}, indent=2))
    finally:
        try:
            command(a.port, 'quit')
        except OSError:
            pass
        time.sleep(0.5)
        if proc.poll() is None:
            proc.terminate()
            try:
                proc.wait(timeout=10)
            except subprocess.TimeoutExpired:
                proc.kill()
        log.close()
    return 0 if report.get('ok') else 1


if __name__ == '__main__':
    raise SystemExit(main())
