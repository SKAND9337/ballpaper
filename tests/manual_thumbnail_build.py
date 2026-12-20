#!/usr/bin/env python3
"""Exercise Build now and verify ordinary app runs do not emit profiling reports."""
import json, os, subprocess as sp, time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, png, start, stop, wait_for, processes, logs

W, H = 1100, 1400
env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
           XDG_STATE_HOME=str(ARTIFACTS/'state'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
           WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='1', WLR_RENDERER='gles2',
           BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'), DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY', 'DISPLAY', 'SWAYSOCK', 'NIRI_SOCKET', 'UMBRIEL_SOCKET',
            'HYPRLAND_INSTANCE_SIGNATURE', 'DBUS_SESSION_BUS_ADDRESS'):
    env.pop(key, None)
report_path = ARTIFACTS/'state/ballpaper/thumbnail-cache-performance.json'
def thumbnails():
    return {str(p): (p.stat().st_size, p.stat().st_mtime_ns)
            for p in (ARTIFACTS/'cache/thumbnails/large').glob('*.png')}
try:
    for i in range(6):
        png(LIBRARY/f'{i}.png', 512, 288, lambda x, y, i=i: ((x+i*30)%256, y%256, 140))
    config = ARTIFACTS/'sway.conf'
    config.write_text(f'output HEADLESS-1 mode {W}x{H}\nseat seat0 fallback true\nfor_window [app_id="ballpaper"] border none\n')
    start(['sway', '-c', str(config)], env, 'sway')
    env['WAYLAND_DISPLAY'] = wait_for(lambda: next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()), None), 'No compositor')
    app = start([str(BIN/'ballpaper'), '--appearance', '--directory', str(LIBRARY)], env, 'app')
    time.sleep(1)
    pointer = sp.Popen([str(BIN/'pointer-test-driver'), 'HEADLESS-1'], env=env,
                      stdin=sp.PIPE, stdout=sp.PIPE, text=True, start_new_session=True)
    processes.append(pointer)
    assert pointer.stdout.readline().strip() == 'ready'
    def build():
        # A tall output shows the whole App Settings page without scrolling.
        for command in (f'move 954 977 {W} {H}', 'click'):
            pointer.stdin.write(command+'\n'); pointer.stdin.flush()
            assert pointer.stdout.readline().strip() == 'ok'
    build()
    wait_for(lambda: len(thumbnails()) == 6, 'Manual build did not prepare every thumbnail')
    # Allow completion to reach the UI before clicking the button again.
    time.sleep(.5)
    cold = thumbnails()
    assert all(size > 0 for size, _ in cold.values())
    assert not report_path.exists(), 'Manual build still saved a performance report'
    # An old diagnostic report is user data: neither refresh it nor remove it.
    report_path.parent.mkdir(parents=True, exist_ok=True)
    old_report = '{"event":"thumbnail_cache_performance","previous_run":true}\n'
    report_path.write_text(old_report)
    build()
    time.sleep(.5)
    assert thumbnails() == cold, 'Cached thumbnails were rewritten'
    assert report_path.read_text() == old_report, 'Ordinary build changed an old performance report'
    assert 'thumbnail_cache_performance' not in (ARTIFACTS/'app.log').read_text(), 'Manual build still logged a performance event'
    assert app.poll() is None, 'Manual build crashed the picker'
    print(json.dumps(dict(result='passed', checks=['manual action', 'thumbnail creation', 'cache reuse', 'no performance event', 'no report writes'],
                          artifacts=str(ARTIFACTS)), indent=2))
finally:
    for process in reversed(processes): stop(process)
    for log in logs: log.close()
    print('Artifacts:', ARTIFACTS, flush=True)
