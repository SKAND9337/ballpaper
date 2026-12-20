#!/usr/bin/env python3
"""Exercise Build now and its saved/logged performance report in an isolated compositor."""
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
def report():
    return json.loads(report_path.read_text())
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
    cold = wait_for(report, 'Manual build did not save its performance report')
    assert cold['status'] == 'completed' and cold['total'] == cold['processed'] == 6
    assert cold['created'] > 0 and cold['written_bytes'] > 0 and cold['write_limit_bytes'] is None
    assert cold['source_reads_by_format']['png'] > 0 and cold['worker_seconds']['resize'] > 0
    time.sleep(.25)
    build()
    warm = wait_for(lambda: (value if (value := report())['finished_unix_ms'] != cold['finished_unix_ms'] else None),
                    'Second manual run did not replace the report')
    assert warm['status'] == 'completed' and warm['cached'] == 6 and warm['created'] == 0
    assert warm['source_bytes_read'] == warm['written_bytes'] == 0
    events = [json.loads(line.split('ballpaper: ', 1)[1]) for line in (ARTIFACTS/'app.log').read_text().splitlines()
              if '"event":"thumbnail_cache_performance"' in line]
    assert events == [cold, warm], 'stderr events and saved reports disagree'
    assert app.poll() is None, 'Manual build crashed the picker'
    print(json.dumps(dict(result='passed', checks=['manual action', 'cold report', 'warm report', 'stderr event', 'saved report'],
                          artifacts=str(ARTIFACTS)), indent=2))
finally:
    for process in reversed(processes): stop(process)
    for log in logs: log.close()
    print('Artifacts:', ARTIFACTS, flush=True)
