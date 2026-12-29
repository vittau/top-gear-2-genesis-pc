#!/usr/bin/env python3
"""recomplauncher.json names real programs and options, and ships in payloads."""
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

REPO = Path(__file__).resolve().parent.parent
SECTION = re.compile(r'\{ \d+, "\w+", "\w+", "(mods\.\w+)", "(\w+)",(.*?)\},\n', re.S)


def option_defaults():
    """{'mods.race60/enabled': '1', ...} from the option table in the game."""
    source = (REPO / 'game/tg2_options.c').read_text(encoding='utf-8')
    names = {key: re.findall(r'"(\w+)"', values) for key, values in re.findall(
        r'static const char \*const (s_\w+_choices)\[\] = \{(.*?)\};', source)}
    result = {}
    for section, key, body in SECTION.findall(source):
        value = re.search(r'\n\s+(\d+), &s_\w+, TG2_OPT_(\w+), (\w+)', body)
        default = value[1] if value[3] == 'NULL' else names[value[3]][int(value[1])]
        result[f'{section}/{key}'] = (default, names.get(value[3], ['0', '1']))
    return result


def check_options(manifest):
    options = option_defaults()
    assert len(options) == 8, options
    seen = set()
    for setting in manifest['settings']:
        for key, value in setting['defaults'].items():
            if key in options:
                seen.add(key)
                assert value == options[key][0], (key, value, options[key])
        for choice in setting.get('choices', []):
            for key, value in choice['set'].items():
                if key in options:
                    assert value in options[key][1], (key, value)
    assert seen == set(options), f'options missing from the file: {set(options) - seen}'


def check_payloads(manifest):
    programs = manifest['start']['program']
    for platform, binary, app in (('linux-x86_64', 'TG2Recomp', None),
                                  ('windows-x64', 'TG2Recomp.exe', None),
                                  ('macos', 'TG2Recomp', 'TG2Recomp.app')):
        with tempfile.TemporaryDirectory() as work:
            work = Path(work)
            (work / 'build/assets').mkdir(parents=True)
            (work / 'build' / binary).write_bytes(b'x')
            (work / 'LICENSE.txt').write_text('x')
            command = [sys.executable, str(REPO / 'tools/release/stage_payload.py'),
                       '--binary', str(work / 'build' / binary), '--target-dir', str(work / 'build'),
                       '--dest', str(work / 'out'), '--version', '0.0.0', '--platform', platform,
                       '--sdl-source', str(work)] + (['--app-bundle', app] if app else [])
            subprocess.run(command, check=True)
            assert json.loads((work / 'out/recomplauncher.json').read_text()) == manifest
            assert (app or binary) in programs and (work / 'out' / (app or binary)).exists()
    appimage = re.search(r'^name="(.+)"$', (REPO / 'tools/release/build-appimage.sh').read_text(), re.M)[1]
    assert appimage in programs, appimage


def main():
    manifest = json.loads((REPO / 'recomplauncher.json').read_text(encoding='utf-8'))
    check_options(manifest)
    check_payloads(manifest)
    print('recomplauncher.json: PASS')


if __name__ == '__main__':
    main()
