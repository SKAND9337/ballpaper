#!/usr/bin/env python3
"""Render deterministic Studio effect frames in an isolated software compositor."""
import os
import subprocess as sp
import time
from settings_io import read_data, write_data
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, png, start, start_keyboard, stop, wait_for, processes, logs

env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
           XDG_CACHE_HOME=str(ARTIFACTS/'cache'), XDG_STATE_HOME=str(ARTIFACTS/'state'),
           WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='1', WLR_RENDERER='pixman', LIBGL_ALWAYS_SOFTWARE='1')
for key in ('WAYLAND_DISPLAY', 'DISPLAY', 'SWAYSOCK', 'DBUS_SESSION_BUS_ADDRESS', 'GBM_BACKEND', '__GLX_VENDOR_LIBRARY_NAME'):
    env.pop(key, None)
try:
    config = ARTIFACTS/'sway.conf'
    config.write_text('output HEADLESS-1 mode 1024x768\nseat seat0 fallback true\nfor_window [app_id="ballpaper"] border none\n')
    start(['sway', '-c', str(config)], env, 'sway')
    env['WAYLAND_DISPLAY'] = wait_for(lambda: next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()), None), 'Compositor failed')
    env['SWAYSOCK'] = str(next(RUNTIME.glob('sway-ipc.*.sock')))
    start_keyboard(env)
    sp.run([str(BIN/'studio-frames'), str(ARTIFACTS)], env=env, check=True, timeout=120)
    for name, colour in [('warm', (220,65,30)), ('cool', (30,90,210))]:
        png(LIBRARY/(name+'.png'), 320, 180, lambda x,y,c=colour:c)
    app = start([str(BIN/'ballpaper'), '--effects', '--directory', str(LIBRARY)], env, 'effects-ui')
    time.sleep(1.5)
    pointer = sp.Popen([str(BIN/'pointer-test-driver'), 'HEADLESS-1'], env=env,
                      stdin=sp.PIPE, stdout=sp.PIPE, text=True, start_new_session=True)
    processes.append(pointer)
    assert pointer.stdout.readline().strip() == 'ready'
    def point(command):
        pointer.stdin.write(command+'\n'); pointer.stdin.flush()
        assert pointer.stdout.readline().strip() == 'ok'
    def click(x, y):
        point(f'move {x} {y} 1024 768'); time.sleep(.08)
        point('click'); time.sleep(.2)
    def keys(*args):
        sp.run(['wtype', '-s', '80', *args, '-s', '60'], env=env, check=True)
    def shot(name):
        sp.run(['grim', '-o', 'HEADLESS-1', str(ARTIFACTS/(name+'.png'))], env=env, check=True)
    keys('-M', 'ctrl', 'f', '-m', 'ctrl', 'photo cutout', '-k', 'Return')
    click(350, 250)
    shot('cutout-editor-opened')
    click(650, 298)
    keys('-k', 'Up', '-k', 'Up', '-k', 'Return')
    click(850, 348)
    keys('-M', 'ctrl', 's', '-m', 'ctrl')
    settings = ARTIFACTS/'config/ballpaper/transitions.toml'
    saved = wait_for(lambda: read_data(settings) if settings.exists() else None, 'Effect settings were not saved')
    shot('cutout-controls')
    assert saved['effect'] == 'photo-cutout' and saved['cutout_shape'] == 'polygon', saved
    assert saved['cutout_sides'] >= 9, saved
    shot('cutout-controls')
    stop(app)
    app = start([str(BIN/'ballpaper'), '--effects', '--directory', str(LIBRARY)], env, 'effects-reopened')
    time.sleep(1)
    keys('-k', 'Return')
    time.sleep(.4)
    keys('-M', 'ctrl', 's', '-m', 'ctrl')
    assert read_data(settings) == saved, 'Reopening lost cutout settings'
    sp.run(['swaymsg', '[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position center'],
           env=env, check=True, stdout=sp.DEVNULL)
    time.sleep(.4); shot('cutout-controls-compact')
    assert app.poll() is None, 'Effect editor crashed'
    print('Cutout controls, save/reopen and compact UI passed')
    stop(app)
    app = start([str(BIN/'ballpaper'), '--effects', '--directory', str(LIBRARY)], env, 'slats-controls')
    time.sleep(1)
    keys('-M', 'ctrl', 'f', '-m', 'ctrl', 'spinning slats', '-k', 'Return')
    click(350, 250)
    keys('-M', 'ctrl', 's', '-m', 'ctrl')
    assert read_data(settings)['slat_page_turns'] == 2, 'Wrong page-turn default'
    click(650, 302)
    keys('-M', 'ctrl', 's', '-m', 'ctrl')
    saved = read_data(settings)
    assert saved['effect'] == 'slat-turn' and saved['slat_page_turns'] == 4, saved
    shot('slats-page-turns')
    stop(app)
    app = start([str(BIN/'ballpaper'), '--effects', '--directory', str(LIBRARY)], env, 'slats-reopened')
    time.sleep(1); keys('-k', 'Return'); time.sleep(.3)
    keys('-M', 'ctrl', 's', '-m', 'ctrl')
    assert read_data(settings) == saved, 'Reopening lost page turns'
    print('Page-turn slider and save/reopen passed')
    stop(app)
    layer = ARTIFACTS/'config/ballpaper/layer.toml'
    write_data(layer, {'version':1, 'view':'slices', 'layouts':{'slices':{'expansion_effect':'slat-turn', 'slat_page_turns':2}}})
    app = start([str(BIN/'ballpaper'), '--settings', '--view', 'slices', '--directory', str(LIBRARY)], env, 'picker-page-turns')
    time.sleep(1)
    click(930, 150)
    shot('picker-animation-opened')
    point('move 800 550 1024 768'); point('wheel 4'); time.sleep(.3)
    click(745, 506)
    click(930, 727)
    shot('picker-page-turns-edited')
    assert read_data(layer)['layouts']['slices']['slat_page_turns'] == 3, 'Picker page-turn control did not save'
    assert read_data(settings)['slat_page_turns'] == 4, 'Picker control changed automatic rotation'
    shot('picker-page-turns')
    print('Independent picker page-turn control passed')
finally:
    for process in reversed(processes): stop(process)
    for log in logs: log.close()
    print('Artifacts:', ARTIFACTS)
