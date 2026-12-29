#!/usr/bin/env python3
"""Run the standalone tests sequentially, with a fresh interpreter for each."""
from importlib.util import find_spec
import os
from pathlib import Path
import shutil
import subprocess
import sys

TOOLS = Path(__file__).resolve().parent
BUILD = TOOLS.parent / 'build'
ROM = Path.home() / 'roms/genesis/tg2.bin'


def missing(test):
    for module in {'test_road_fit': ['numpy'], 'test_tg2_controls': ['PIL']}.get(test, []):
        if find_spec(module) is None:
            return f'missing module {module}'
    if test in ('test_hud_vectors', 'test_tg2_controls', 'test_tg2_password') and not ROM.is_file():
        return f'missing ROM {ROM}'
    if test not in ('test_tg2_controls', 'test_tg2_password'):
        cc = 'cc' if test == 'test_rts_dispatch' else os.environ.get('CC', 'cc')
        if not shutil.which(cc):
            return f'missing compiler {cc}'
    if test == 'test_rom_autodetect' and not hasattr(os, 'mkfifo'):
        return 'requires os.mkfifo'
    for name, binary in [('test_tg2_controls', 'TG2Recomp'), ('test_rts_dispatch', 'GenesisRecomp')]:
        if test == name and not (BUILD / binary).is_file():
            return f'missing build/{binary}'


def main():
    failed = False
    for path in sorted(TOOLS.glob('test_*.py')):
        reason = missing(path.stem)
        if reason:
            print(f'{path.name} SKIPPED ({reason})', flush=True)
            continue
        result = subprocess.run([sys.executable, str(path)], cwd=TOOLS.parent,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if result.returncode:
            failed = True
            log = BUILD / 'test-logs' / (path.stem + '.log')
            log.parent.mkdir(parents=True, exist_ok=True)
            log.write_bytes(result.stdout)
            print(f'{path.name} FAILED (exit {result.returncode}, see {log})', flush=True)
        else:
            print(f'{path.name} PASSED', flush=True)
    return int(failed)


if __name__ == '__main__':
    sys.exit(main())
