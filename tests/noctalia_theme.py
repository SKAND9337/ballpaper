#!/usr/bin/env python3
"""Optional real-Noctalia compatibility test; requires noctalia on PATH.
Run via nix develop --command python3 tests/noctalia_theme.py.
Uses a private compositor and configuration, never the running desktop shell.
"""
import json
import os
from pathlib import Path
import shutil
import subprocess as sp
import time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, png, start, stop, wait_for, processes, logs

noctalia = shutil.which('noctalia')
if not noctalia:
    raise SystemExit('This optional compatibility test requires Noctalia on PATH')
env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_STATE_HOME=str(ARTIFACTS/'state'),
           BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),
           XDG_CONFIG_HOME=str(ARTIFACTS/'config'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
           NOCTALIA_CONFIG_HOME=str(ARTIFACTS/'custom-config'), NOCTALIA_STATE_HOME=str(ARTIFACTS/'state'),
           NOCTALIA_DATA_HOME=str(ARTIFACTS/'data'), WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='1',
           WLR_RENDERER='pixman', LIBGL_ALWAYS_SOFTWARE='1')
for key in ('WAYLAND_DISPLAY', 'DISPLAY', 'DBUS_SESSION_BUS_ADDRESS', 'SWAYSOCK',
            'UMBRIEL_SOCKET', 'NIRI_SOCKET', 'HYPRLAND_INSTANCE_SIGNATURE'):
    env.pop(key, None)
try:
    conf = ARTIFACTS/'sway.conf'
    conf.write_text('output HEADLESS-1 mode 1160x760\nseat seat0 fallback true\n')
    start(['sway', '-c', str(conf)], env, 'sway')
    env['WAYLAND_DISPLAY'] = wait_for(lambda: next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()), None), 'Sway failed')
    config = Path(env['NOCTALIA_CONFIG_HOME'])/'noctalia'; config.mkdir(parents=True)
    resolved = ARTIFACTS/'resolved-primary.txt'
    template = config/'probe.txt'
    template.write_text('{{colors.primary.default.hex}}')
    (config/'config.toml').write_text('[theme]\nsource="builtin"\nbuiltin="Noctalia"\nmode="dark"\n'
        f'[theme.templates.user.probe]\ninput_path="{template}"\noutput_path="{resolved}"\n')
    shell = start([noctalia], env, 'noctalia')
    wait_for(lambda: (RUNTIME/('noctalia-'+env['WAYLAND_DISPLAY']+'.sock')).exists(), 'Noctalia failed')
    path = LIBRARY/'test.png'
    png(path, 160, 100, lambda x, y: (x % 256, y*2 % 256, (x+y) % 256))

    def ctl(*args):
        return json.loads(sp.check_output([str(BIN/'ballpaperctl'), *map(str, args)], env=env))

    def msg(*args):
        return sp.check_output([noctalia, 'msg', *args], env=env).decode().strip()

    ctl('colors', 'generate', path)
    ctl('colors', 'set', 'color4', '#123456')
    ctl('colors', 'apply', 'noctalia')
    assert msg('color-scheme-get') == 'custom ballpaper'
    assert msg('theme-mode-get') == 'dark'
    expected = json.loads((config/'palettes/ballpaper.json').read_text())['dark']['mPrimary']
    wait_for(lambda: resolved.read_text().strip() == expected, 'Noctalia did not resolve the first exported accent')
    ctl('colors', 'set', 'color4', '#abcdef')
    ctl('colors', 'apply', 'noctalia')
    assert msg('color-scheme-get') == 'custom ballpaper'
    expected = json.loads((config/'palettes/ballpaper.json').read_text())['dark']['mPrimary']
    wait_for(lambda: resolved.read_text().strip() == expected, 'Noctalia kept the old resolved accent after a repeated export')
    ctl('colors', 'targets', 'noctalia'); ctl('colors', 'follow', 'on'); ctl('colors', 'style', 'neon')
    daemon = start([str(BIN/'ballpaperd')], env, 'ballpaperd')
    wait_for(lambda: (RUNTIME/'ballpaper.sock').exists(), 'Wallpaper daemon failed')
    accents = []
    for index in range(3):
        directory = LIBRARY/f'selection-{index}'; directory.mkdir()
        wallpaper = directory/f'wallpaper-{index}.png'
        png(wallpaper, 160, 100, lambda x, y, index=index: tuple(40 + (x+y)%160 if c == index else 5 + y%25 for c in range(3)))
        # Exercise the same layer-picker handoff as the desktop hotkey, including
        # its present=false background commit, rather than only CLI assignments.
        picker = start([str(BIN/'ballpaper'), '--layer', '--view', 'slices', '--directory', str(directory)], env, f'picker-{index}')
        time.sleep(.7)
        sp.run(['wtype', '-s', '200', '-k', 'Return', '-s', '100'], env=env, check=True)
        wait_for(lambda: picker.poll() is not None, 'Layer picker did not finish its wallpaper handoff')
        assert picker.returncode == 0
        wait_for(lambda: ctl('status')['theme']['wallpaper'] == str(wallpaper) and not ctl('status')['theme']['busy'], 'Automatic theme did not finish')
        expected = json.loads((config/'palettes/ballpaper.json').read_text())['dark']['mPrimary']
        wait_for(lambda: resolved.read_text().strip() == expected, 'Noctalia did not resolve the automatically updated accent')
        assert ctl('colors', 'show')['wallpaper'] == str(wallpaper), 'Automatic updates left the saved editor palette stale'
        ctl('colors', 'apply')
        wait_for(lambda: resolved.read_text().strip() == expected, 'Apply now reverted the automatic palette')
        assert json.loads((config/'palettes/ballpaper.json').read_text())['dark']['mPrimary'] == expected
        accents.append(expected)
    assert len(set(accents)) == 3, ('Different wallpapers generated identical accents', accents)
    # Render the user's three accent families in Noctalia's actual control centre.
    # The generated ANSI colours remain exact while the shell gets readable accents.
    ctl('colors', 'set', 'color0', '#050505'); ctl('colors', 'set', 'color15', '#e8e8e8')
    msg('panel-open', 'control-center')
    for name, accent in [('red', '#7a1e1e'), ('cyan', '#66ccff'), ('orange', '#8d400a')]:
        ctl('colors', 'set', 'color4', accent); ctl('colors', 'apply', 'noctalia')
        expected = json.loads((config/'palettes/ballpaper.json').read_text())['dark']['mPrimary']
        wait_for(lambda: resolved.read_text().strip() == expected, 'Control-centre palette did not update')
        time.sleep(.6)
        sp.run(['grim', '-o', 'HEADLESS-1', str(ARTIFACTS/f'noctalia-{name}.png')], env=env, check=True)
    msg('theme-mode-set', 'light'); assert msg('theme-mode-get') == 'light'
    ctl('colors', 'apply', 'noctalia'); assert msg('theme-mode-get') == 'light'
    time.sleep(.5)
    log = (ARTIFACTS/'noctalia.log').read_text()
    assert 'not found or invalid' not in log and 'failed to parse community palette' not in log
    assert shell.poll() is None
    sp.run(['grim', '-o', 'HEADLESS-1', str(ARTIFACTS/'noctalia-custom.png')], env=env, check=True)
    # Read Noctalia's actual merged TOML export and restore favourite settings.
    assert msg('config-set', 'wallpaper.favorite', '[{path=' + json.dumps(str(path)) + ', palette_source="builtin", builtin_palette="Noctalia", theme_mode="dark"}]') == 'ok'
    ctl('colors', 'noctalia-saved', 'on')
    ctl('apply', path)
    wait_for(lambda: not ctl('status')['theme']['busy'] and msg('color-scheme-get') == 'builtin Noctalia', 'Real saved favourite was not restored')
    wait_for(lambda: msg('theme-mode-get') == 'dark', 'Saved favourite mode was not restored')
    assert not ctl('status')['theme']['error']
    ctl('apply', wallpaper)
    wait_for(lambda: all(not row['pending'] for row in ctl('status')['outputs']) and not ctl('status')['theme']['busy'], 'Unmatched wallpaper did not settle')
    assert msg('color-scheme-get') == 'builtin Noctalia', 'Unmatched wallpaper changed active scheme'
    print('Passed: real Noctalia accepts both variants, selects ballpaper, refreshes repeated exports and preserves mode, and restores saved favourites without changing unmatched wallpapers')
finally:
    try: (ARTIFACTS/'final-status.json').write_text(json.dumps(ctl('status'), indent=2))
    except Exception: pass
    for process in reversed(processes): stop(process)
    for log in logs: log.close()
    print('Artifacts:', ARTIFACTS)
