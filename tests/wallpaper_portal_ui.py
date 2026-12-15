#!/usr/bin/env python3
"""Portal client -> private frontend -> real backend, on an isolated compositor."""
import json
import os
import subprocess as sp
import time
import socket
import struct
import signal
from pathlib import Path
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, png, start, stop, wait_for, start_keyboard, processes, logs

env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
           XDG_STATE_HOME=str(ARTIFACTS/'state'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
           BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'), WLR_BACKENDS='headless',
           WLR_HEADLESS_OUTPUTS='2', WLR_RENDERER='pixman', LIBGL_ALWAYS_SOFTWARE='1',
           DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent', PULSE_SERVER='unix:/nonexistent')
for key in ('WAYLAND_DISPLAY', 'DISPLAY', 'SWAYSOCK', 'UMBRIEL_SOCKET', 'NIRI_SOCKET',
            'HYPRLAND_INSTANCE_SIGNATURE', 'DBUS_SESSION_BUS_ADDRESS'):
    env.pop(key, None)

def ctl(*args): return json.loads(sp.check_output([str(BIN/'ballpaperctl'), *map(str, args)], env=env))
def keys(*args): sp.run(['wtype', '-s', '150', *args, '-s', '150'], env=env, check=True)
def tree(): return json.loads(sp.check_output(['swaymsg', '-t', 'get_tree', '-r'], env=env))
def nodes(node):
    yield node
    for child in node.get('nodes', []) + node.get('floating_nodes', []): yield from nodes(child)
def preview(): return any(n.get('app_id') == 'ballpaper.portal' for n in nodes(tree()))
def shot(name): sp.run(['grim', '-o', 'HEADLESS-1', str(ARTIFACTS/(name+'.png'))], env=env, check=True)
def pixel(output):
    _, size, _, data = sp.check_output(['grim', '-o', output, '-t', 'ppm', '-'], env=env).split(b'\n', 3)
    w, h = map(int, size.split()); at = ((h//2)*w+w//2)*3
    return tuple(data[at:at+3])
def paths(): return [r['current']['path'] for r in ctl('status')['outputs'] if r.get('current') and not r['pending']]
def portal(file, *args):
    proc = sp.Popen([str(BIN/'ballpaperctl'), 'portal', str(file), *args], env=env, stdout=sp.PIPE, stderr=sp.PIPE, text=True, start_new_session=True)
    processes.append(proc); return proc
def stop_daemon():
    if not (RUNTIME/'ballpaper.sock').exists(): return
    peer = socket.socket(socket.AF_UNIX)
    try:
        peer.connect(str(RUNTIME/'ballpaper.sock'))
        pid, uid, gid = struct.unpack('3i', peer.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED, 12))
        if uid == os.getuid(): os.kill(pid, signal.SIGTERM)
    except (OSError, ProcessLookupError): pass
    finally: peer.close()

try:
    image = LIBRARY/'blue # wallpaper.png'; png(image, 120, 80, lambda x,y:(35,80,210))
    conf = ARTIFACTS/'sway.conf'
    conf.write_text('output HEADLESS-1 mode 1280x900 pos 0 0\noutput HEADLESS-2 mode 800x600 pos 1280 0\n'
                    'seat seat0 fallback true\nfocus_follows_mouse no\ndefault_border none\n')
    start(['sway', '-c', str(conf)], env, 'sway')
    env['WAYLAND_DISPLAY'] = wait_for(lambda: next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()), None), 'No compositor')
    env['SWAYSOCK'] = str(next(RUNTIME.glob('sway-ipc.*.sock'))); start_keyboard(env)
    sp.run(['swaymsg', 'focus output HEADLESS-1'], env=env, check=True, stdout=sp.DEVNULL)
    real_portal = os.environ.get('BALLPAPER_TEST_PORTAL')
    if real_portal:
        services = ARTIFACTS/'services'; services.mkdir()
        (services/'org.freedesktop.impl.portal.desktop.ballpaper.service').write_text(
            '[D-BUS Service]\nName=org.freedesktop.impl.portal.desktop.ballpaper\nExec='+str(BIN/'ballpaper-portal')+'\n')
        env['BALLPAPER_TEST_SERVICE_DIR'] = str(services)
    frontend = sp.Popen([str(BIN/'wallpaper-portal-test'), '--access' if real_portal else '--serve'], env=env, stdin=sp.PIPE, stdout=sp.PIPE, text=True, start_new_session=True)
    processes.append(frontend); env['DBUS_SESSION_BUS_ADDRESS'] = frontend.stdout.readline().strip()
    assert env['DBUS_SESSION_BUS_ADDRESS'].startswith('unix:')
    if not real_portal:
        start([str(BIN/'ballpaper-portal')], env, 'backend'); time.sleep(.4)
    if real_portal:
        portal_dir = ARTIFACTS/'portals'; portal_dir.mkdir()
        (portal_dir/'ballpaper.portal').write_text('[portal]\nDBusName=org.freedesktop.impl.portal.desktop.ballpaper\nInterfaces=org.freedesktop.impl.portal.Wallpaper;\n')
        (portal_dir/'testaccess.portal').write_text('[portal]\nDBusName=org.freedesktop.impl.portal.desktop.testaccess\nInterfaces=org.freedesktop.impl.portal.Access;\n')
        config_dir = ARTIFACTS/'config/xdg-desktop-portal'; config_dir.mkdir(parents=True, exist_ok=True)
        (config_dir/'portals.conf').write_text('[preferred]\norg.freedesktop.impl.portal.Access=testaccess\norg.freedesktop.impl.portal.Wallpaper=ballpaper\n')
        # The test override controls both backend discovery and configuration lookup.
        (portal_dir/'portals.conf').write_text((config_dir/'portals.conf').read_text())
        env['XDG_DESKTOP_PORTAL_DIR'] = str(portal_dir)
        env['XDG_CURRENT_DESKTOP'] = 'ballpaper-test'
        start([str(Path(real_portal).parent/'xdg-permission-store')], env, 'permissions')
        start([real_portal, '--verbose'], env, 'real-frontend'); time.sleep(1)
    # A request can preview and cancel without starting the wallpaper daemon.
    request = portal(image); wait_for(preview, 'No native portal preview'); time.sleep(.5); shot('portal-preview')
    assert not (RUNTIME/'ballpaper.sock').exists()
    keys('-k','Escape'); out, err = request.communicate(timeout=8)
    assert request.returncode == 1 and json.loads(out)['cancelled'], (out, err)
    assert not list((ARTIFACTS/'state/ballpaper/portal-wallpapers').iterdir())
    # Acceptance starts the daemon, changes both outputs, and preserves the file.
    request = portal(image); wait_for(preview, 'No second preview'); time.sleep(.5)
    keys('-k','Tab','-k','Return'); out, err = request.communicate(timeout=15)
    assert request.returncode == 0 and json.loads(out)['ok'], (out, err)
    assigned = paths(); assert len(assigned) == 2 and len(set(assigned)) == 1
    kept = Path(assigned[0]); assert kept != image and kept.read_bytes() == image.read_bytes()
    wait_for(lambda: pixel('HEADLESS-1') == (35,80,210) and pixel('HEADLESS-2') == (35,80,210), 'Portal wallpaper pixels differ')
    shot('portal-applied')
    for target in ('lockscreen', 'both'):
        request = portal(image, '--set-on', target); out, err = request.communicate(timeout=5)
        assert request.returncode != 0 and not preview() and paths() == assigned, (out, err)
    ctl('backgrounds', 'select', 'lockscreen', 'custom')
    ctl('backgrounds', 'enable', 'lockscreen')
    lock_image = ARTIFACTS/'lock.png'; png(lock_image, 64, 64, lambda x,y:(90,180,30))
    lock_path = Path(ctl('backgrounds', 'status')['lockscreen']['image'])
    request = portal(lock_image, '--set-on', 'lockscreen')
    wait_for(preview, 'Lock screen confirmation missing'); time.sleep(.3); keys('-k','Escape')
    request.communicate(timeout=5); assert request.returncode != 0 and not lock_path.exists()
    request = portal(lock_image, '--set-on', 'lockscreen')
    wait_for(preview, 'Lock screen confirmation missing'); time.sleep(.3); keys('-k','Tab','-k','Return')
    out, err = request.communicate(timeout=15)
    assert request.returncode == 0 and lock_path.exists() and paths() == assigned, (out, err)
    locked = lock_path.read_bytes()
    request = portal(image, '--set-on', 'both')
    wait_for(preview, 'Combined confirmation missing'); time.sleep(.3); keys('-k','Tab','-k','Return')
    out, err = request.communicate(timeout=15)
    assert request.returncode == 0 and lock_path.read_bytes() != locked and paths() == assigned, (out, err)
    bad = ARTIFACTS/'broken.png'; bad.write_text('not an image')
    request = portal(bad); out, err = request.communicate(timeout=5)
    assert request.returncode != 0 and not preview() and paths() == assigned, (out, err)
    # Keyboard-accessible Library action, including compact menu layout.
    app = start([str(BIN/'ballpaper'), '--windowed', '--directory', str(LIBRARY)], env, 'picker'); time.sleep(1)
    sp.run(['swaymsg', '[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position 0 px 0 px'], env=env, check=True, stdout=sp.DEVNULL)
    keys('-k','Menu'); shot('portal-menu-compact'); keys('-k','End','-k','Up','-k','Return'); shot('portal-targets-compact')
    keys('-k','Home','-k','Return'); wait_for(preview, 'Library action did not open portal preview'); time.sleep(.4); keys('-k','Escape')
    wait_for(lambda:not preview(), 'Cancelled preview stayed open'); assert paths() == assigned
    keys('-k','Menu','-k','End','-k','Return','-k','End','-k','Return')
    time.sleep(.3);shot('background-setup-compact')
    stop(app)
    # Delete the source and restart ballpaperd: the imported copy must restore.
    image.unlink()
    stop_daemon(); wait_for(lambda:not (RUNTIME/'ballpaper.sock').exists(), 'Daemon did not stop')
    start([str(BIN/'ballpaperd')], env, 'daemon-restored')
    wait_for(lambda: paths() == assigned, 'Preserved image did not restore')
    wait_for(lambda: pixel('HEADLESS-1') == (35,80,210) and pixel('HEADLESS-2') == (35,80,210), 'Restored image pixels differ')
    print(json.dumps(dict(result='passed', artifacts=str(ARTIFACTS), checks=['preview cancellation', 'daemon autostart', 'both output pixels', 'persistent import', 'disabled targets', 'lockscreen and both targets', 'invalid image', 'compact picker action'])), flush=True)
finally:
    # The backend autostarts a detached daemon; locate only its private socket peer.
    stop_daemon()
    for proc in reversed(processes): stop(proc)
    for log in logs: log.close()
    print('Artifacts:', ARTIFACTS, flush=True)
