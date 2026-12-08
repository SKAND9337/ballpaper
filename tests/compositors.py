#!/usr/bin/env python3
"""Isolated target-compositor smoke checks; no connection to the user's session.
Example: nix develop --command python3 tests/compositors.py --umbriel /path/to/umbriel --niri /path/to/niri
Hyprland/Niri are nested in a private headless Sway host. Umbriel runs headless.
"""
import argparse
import json
import os
from pathlib import Path
import signal
import subprocess as sp
import tempfile
import time

parser = argparse.ArgumentParser()
for name in ('umbriel', 'niri', 'hyprland'):
    parser.add_argument('--' + name, type=Path)
parser.add_argument('--bin', type=Path, default=Path(__file__).resolve().parent.parent / 'build')
parser.add_argument('--library', type=Path, required=True, help='Directory with at least one PNG and one video')
args = parser.parse_args()
targets = [(name, getattr(args, name)) for name in ('umbriel', 'niri', 'hyprland') if getattr(args, name)]
if not targets:
    parser.error('Specify at least one compositor binary')
artifacts = Path(tempfile.mkdtemp(prefix='ppt-', dir='/tmp'))
processes, logs, report = [], [], {}

def start(command, env, name):
    log = open(artifacts / (name + '.log'), 'wb'); logs.append(log)
    proc = sp.Popen(list(map(str, command)), env=env, stdout=log, stderr=log, start_new_session=True)
    processes.append(proc)
    return proc

def wait_for(fn, message, seconds=20):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        try:
            value = fn()
            if value:
                return value
        except (OSError, sp.CalledProcessError, ValueError, KeyError, TypeError):
            pass
        time.sleep(.1)
    raise RuntimeError(message)

def stop(proc):
    try:
        os.killpg(proc.pid, signal.SIGTERM)
    except ProcessLookupError:
        return
    try:
        proc.wait(timeout=4)
    except sp.TimeoutExpired:
        pass
    try:
        os.killpg(proc.pid, signal.SIGKILL)
    except ProcessLookupError:
        pass
    proc.wait()

def sockets(runtime):
    return {path.name for path in runtime.glob('wayland-*') if path.is_socket()}

base = dict(os.environ, LIBGL_ALWAYS_SOFTWARE='1', WLR_RENDERER='gles2', WLR_BACKENDS='headless',
            WLR_HEADLESS_OUTPUTS='1', DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent',
            AQ_DRM_DEVICES='/dev/null', HYPRLAND_NO_SD_VARS='1')
for key in ('WAYLAND_DISPLAY', 'DISPLAY', 'DBUS_SESSION_BUS_ADDRESS', 'SWAYSOCK', 'NIRI_SOCKET', 'HYPRLAND_INSTANCE_SIGNATURE'):
    base.pop(key, None)
try:
    for name, binary in targets:
        try:
            runtime = artifacts / name; runtime.mkdir(mode=0o700)
            env = dict(base, XDG_RUNTIME_DIR=str(runtime), XDG_STATE_HOME=str(runtime / 'state'),
                       XDG_CONFIG_HOME=str(runtime / 'config'), XDG_CACHE_HOME=str(runtime / 'cache'),
                       BALLPAPER_SOCKET=str(runtime / 'ballpaper.sock'))
            before = set(); config = runtime / 'config-file'
            if name == 'umbriel':
                config.write_text('[general]\nxwayland = false\nshow_cheatsheet = false\nautostart = []\n')
            else:
                host_config = runtime / 'sway.conf'
                host_config.write_text('output HEADLESS-1 mode 1600x1000\nseat seat0 fallback true\n')
                start(['sway', '-c', host_config], env, name + '-host')
                env['WAYLAND_DISPLAY'] = wait_for(lambda: next(iter(sockets(runtime)), None), 'Private host did not start')
                before = sockets(runtime)
                if name == 'niri':
                    config.write_text('hotkey-overlay { skip-at-startup; }\nxwayland-satellite { off; }\n')
                else:
                    config.write_text('monitor = ,preferred,auto,1\nmisc {\n disable_hyprland_logo = true\n disable_splash_rendering = true\n}\nxwayland {\n enabled = false\n}\n')
            compositor = start([binary, '-c', config], env, name)
            env['WAYLAND_DISPLAY'] = wait_for(lambda: next(iter(sockets(runtime) - before), None), 'Target compositor did not start')
            daemon = start([args.bin / 'ballpaperd'], env, name + '-daemon')
            def ctl(*command):
                return json.loads(sp.check_output([str(args.bin / 'ballpaperctl'), *map(str, command)], env=env, stderr=sp.DEVNULL))
            def output():
                return ctl('status')['outputs'][0]
            row = wait_for(output, 'Service did not discover output')
            image = next(args.library.glob('*.png')).resolve()
            ctl('apply', image)
            wait_for(lambda: output()['current'] and output()['current']['path'] == str(image) and not output()['pending'], 'Image failed to apply')
            sp.run(['grim', '-o', row['name'], str(artifacts / (name + '-image.png'))], env=env, check=True)
            video = next(path for path in args.library.iterdir() if path.suffix in ('.mkv', '.mp4')).resolve()
            ctl('apply', video)
            wait_for(lambda: output()['current']['path'] == str(video) and not output()['pending'], 'Video failed to apply', seconds=25)
            def frame():
                return sp.check_output(['grim', '-o', row['name'], '-t', 'ppm', '-'], env=env, stderr=sp.DEVNULL)
            first = frame()
            wait_for(lambda: frame() != first, 'Video did not advance')
            ctl('pause'); time.sleep(.4); first = frame(); time.sleep(.4)
            assert frame() == first, 'Video did not pause'
            ctl('resume')
            wait_for(lambda: frame() != first, 'Video did not resume')
            ctl('apply', image)
            wait_for(lambda: output()['current']['path'] == str(image) and not output()['pending'], 'Image did not replace video')
            picker = start([args.bin / 'ballpaper', '--directory', args.library], env, name + '-picker')
            time.sleep(2)
            assert picker.poll() is None, 'Picker exited before capture'
            sp.run(['grim', '-o', row['name'], str(artifacts / (name + '-picker.png'))], env=env, check=True)
            stop(picker)
            assert picker.returncode == 0, f'Picker exit {picker.returncode}'
            assert daemon.poll() is None, 'Picker shutdown stopped service'
            stop(daemon)
            assert daemon.returncode == 0, f'Daemon exit {daemon.returncode}'
            report[name] = {'result': 'passed', 'output': row['name'], 'checks': ['image apply', 'video frames', 'pause/resume', 'video-to-image', 'picker capture', 'clean shutdown']}
        except Exception as error:
            report[name] = {'result': 'failed', 'error': str(error)}
        finally:
            for proc in reversed(processes):
                stop(proc)
        print(name, json.dumps(report[name]), flush=True)
finally:
    for proc in reversed(processes):
        stop(proc)
    for log in logs:
        log.close()
    (artifacts / 'result.json').write_text(json.dumps(report, indent=2))
    print('Artifacts:', artifacts)
raise SystemExit(0 if all(row['result'] == 'passed' for row in report.values()) else 1)
