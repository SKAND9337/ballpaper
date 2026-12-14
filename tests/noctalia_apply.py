#!/usr/bin/env python3
"""Noctalia's active favourite must not silently override an external apply.

Uses an isolated CLI fixture with Noctalia 5.7's global/active theme precedence.
Run with: nix develop --command python3 tests/noctalia_apply.py
"""
import json
import os
from pathlib import Path
import shutil
import subprocess as sp
import sys
import tempfile

from settings_io import write_data

ROOT = Path(__file__).resolve().parent.parent
BIN = Path(os.environ.get('BALLPAPER_TEST_BIN', ROOT / 'build'))

with tempfile.TemporaryDirectory(prefix='ballpaper-noctalia-apply-') as directory:
    root = Path(directory)
    env = dict(os.environ)
    for name in ('NOCTALIA_CONFIG_HOME', 'NOCTALIA_STATE_HOME'):
        env.pop(name, None)
    for name, folder in (('XDG_CONFIG_HOME', 'config'), ('XDG_STATE_HOME', 'state'),
                         ('XDG_CACHE_HOME', 'cache'), ('XDG_RUNTIME_DIR', 'runtime'),
                         ('XDG_CONFIG_DIRS', 'system')):
        (root / folder).mkdir(mode=0o700)
        env[name] = str(root / folder)
    env['NOCTALIA_APPLY_TEST'] = directory
    helpers = root / 'bin'
    helpers.mkdir()
    helper = helpers / 'noctalia'
    helper.write_text(f'#!{sys.executable}\n' + '''
import json, os, pathlib, sys, tomllib
root = pathlib.Path(os.environ['NOCTALIA_APPLY_TEST'])
args = sys.argv[1:]
with (root/'calls').open('a') as out:
    out.write(json.dumps(args) + '\\n')
assert args[0] == 'msg', args
command = args[1]
if (root/'fail').exists() and (root/'fail').read_text() == command:
    print('error: test failure'); sys.exit(0)
state = json.loads((root/'shell.json').read_text())
favorite = state['favorites'].get(state['last'])
if command == 'config-set':
    assert args[2] == 'wallpaper.last.path', args
    state['last'] = tomllib.loads('value = ' + args[3])['value']
elif command == 'color-scheme-set':
    state['global'] = ' '.join(args[2:])
elif command == 'theme-mode-set':
    state['mode'] = args[2]
elif command == 'color-scheme-get':
    print(favorite['scheme'] if favorite else state['global']); sys.exit(0)
elif command == 'theme-mode-get':
    print(favorite['mode'] if favorite else state['mode']); sys.exit(0)
else:
    raise AssertionError(args)
(root/'shell.json').write_text(json.dumps(state))
print('ok')
''')
    helper.chmod(0o755)
    env['PATH'] = str(helpers) + os.pathsep + env['PATH']

    def ctl(*args, okay=True):
        result = sp.run([str(BIN / 'ballpaperctl'), *map(str, args)], env=env,
                        capture_output=True, text=True, timeout=20)
        assert (result.returncode == 0) == okay, (args, result.stdout, result.stderr)
        return json.loads(result.stdout) if okay and result.stdout.strip() else result.stderr

    def state():
        return json.loads((root / 'shell.json').read_text())

    def calls():
        return [json.loads(line) for line in (root / 'calls').read_text().splitlines()]

    # Quotes, backslashes and shell metacharacters must be passed as a TOML value,
    # never interpreted as shell syntax or used to replace the favourites array.
    image = root / 'code Geass "quoted" $(false) \\ image.png'
    other = root / 'other.png'
    shutil.copyfile(ROOT / 'tests/fixtures/themes/source.png', image)
    shutil.copyfile(image, other)
    noctalia = root / 'config/noctalia'
    noctalia.mkdir()
    write_data(noctalia / 'test.toml', {'wallpaper': {'favorite': [
        {'path': str(image), 'palette_source': 'wallpaper', 'wallpaper_scheme': 'vibrant', 'theme_mode': 'dark'},
        {'path': str(other), 'palette_source': 'builtin', 'builtin_palette': 'Noctalia', 'theme_mode': 'dark'},
    ]}})
    original_favorites = {
        str(image): {'scheme': 'wallpaper vibrant', 'mode': 'dark'},
        str(other): {'scheme': 'builtin Noctalia', 'mode': 'dark'},
    }
    (root / 'shell.json').write_text(json.dumps({
        'favorites': original_favorites, 'last': str(other), 'global': 'builtin Noctalia', 'mode': 'dark',
    }))
    report = ctl('colors', 'import-noctalia')
    assert report['imported'] == 2 and not report['issues'], report
    ctl('palettes', 'load', 'vibrant')
    assert ctl('colors', 'apply', 'noctalia')['applied']
    assert state()['last'] == str(image)
    assert state()['global'] == 'wallpaper vibrant'
    assert state()['favorites'] == original_favorites
    assert not list((noctalia / 'palettes').glob('ballpaper-*.json'))
    assert ['msg', 'color-scheme-set', 'wallpaper', 'vibrant'] in calls()

    ctl('palettes', 'load', 'Noctalia')
    assert ctl('colors', 'apply', 'noctalia')['applied']
    assert state()['last'] == str(other)
    assert state()['global'] == 'builtin Noctalia'

    # An unassociated image still gets the exact portable custom palette.
    unassociated = root / 'unassociated.png'
    shutil.copyfile(image, unassociated)
    ctl('colors', 'generate', unassociated, 'vibrant')
    assert ctl('colors', 'apply', 'noctalia')['applied']
    assert state()['global'].startswith('custom ballpaper-')
    exported = json.loads((noctalia / 'palettes' / (state()['global'].split()[1] + '.json')).read_text())
    assert exported['dark']['primary'] == ctl('colors', 'show')['colors']['primary']['dark']['color']

    # Edited imports must not be mistaken for their original native scheme.
    ctl('palettes', 'load', 'vibrant')
    ctl('colors', 'set', 'primary', '#123456')
    before = len(calls())
    failure = ctl('colors', 'apply', 'noctalia', okay=False)
    assert "Noctalia kept 'wallpaper vibrant' active" in failure, failure
    assert state()['favorites'] == original_favorites
    assert not any(row[1] == 'theme-mode-set' for row in calls()[before:])

    # Errors from either synchronisation or readback cannot become success.
    for command in ('config-set', 'color-scheme-get'):
        (root / 'fail').write_text(command)
        failure = ctl('colors', 'apply', 'noctalia', okay=False)
        assert command + ' failed' in failure, failure
    (root / 'fail').unlink()

    ctl('palettes', 'load', 'vibrant')
    changed = state()
    changed['favorites'][str(image)]['mode'] = 'light'
    (root / 'shell.json').write_text(json.dumps(changed))
    failure = ctl('colors', 'apply', 'noctalia', okay=False)
    assert 'active light/dark mode differs' in failure, failure
    assert state()['favorites'] == changed['favorites']
    print('Passed: wallpaper context, native presets, portable fallback, favourite preservation, quoting and active-theme verification')
