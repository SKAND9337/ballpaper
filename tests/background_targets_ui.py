#!/usr/bin/env python3
"""Consume Ballpaper exports with real swaylock and ReGreet on private Sway.

No Noctalia, Umbriel, system greeter, or real authentication service is involved.
"""
import json
import os
from pathlib import Path
import select
import subprocess as sp
import time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, png, start, stop, wait_for, processes, logs

env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
           XDG_STATE_HOME=str(ARTIFACTS/'state'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
           WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='1', WLR_RENDERER='pixman',
           LIBGL_ALWAYS_SOFTWARE='1', DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY', 'DISPLAY', 'SWAYSOCK', 'UMBRIEL_SOCKET', 'NIRI_SOCKET',
            'HYPRLAND_INSTANCE_SIGNATURE', 'DBUS_SESSION_BUS_ADDRESS'):
    env.pop(key, None)

def ctl(*args):
    return json.loads(sp.check_output([str(BIN/'ballpaperctl'), *map(str,args)], env=env))

def tree_has(app):
    tree=json.loads(sp.check_output(['swaymsg','-t','get_tree','-r'], env=env))
    def nodes(n):
        yield n
        for child in n.get('nodes',[])+n.get('floating_nodes',[]): yield from nodes(child)
    return any(app.lower() in (n.get('app_id') or '').lower() for n in nodes(tree))

accounts=None
try:
    config=ARTIFACTS/'sway.conf'
    config.write_text('output HEADLESS-1 mode 1280x800\nseat seat0 fallback true\ndefault_border none\n')
    compositor=start(['sway','-c',str(config)],env,'sway')
    display=wait_for(lambda:next((p for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No private compositor')
    env['WAYLAND_DISPLAY']=display.name
    env['SWAYSOCK']=str(wait_for(lambda:next(RUNTIME.glob('sway-ipc.*.sock'),None),'No private IPC'))
    image=LIBRARY/'background.png';png(image,128,80,lambda x,y:(24,110,175))
    ctl('backgrounds','select','lockscreen','swaylock')
    ctl('backgrounds','enable','lockscreen')
    lock=Path(ctl('backgrounds','set','lockscreen',image)['image'])
    greeter=Path(ctl('backgrounds','export','greeter',image)['exported_image'])
    image.unlink();assert lock.is_file() and greeter.is_file(), 'Exports depended on original media'
    accounts=sp.Popen([str(BIN/'greeter-accounts-fixture')],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True)
    env['DBUS_SYSTEM_BUS_ADDRESS']=accounts.stdout.readline().strip()
    assert env['DBUS_SYSTEM_BUS_ADDRESS'].startswith('unix:')
    sessions=ARTIFACTS/'data/wayland-sessions';sessions.mkdir(parents=True)
    (sessions/'test.desktop').write_text('[Desktop Entry]\nName=Background test\nExec=/bin/false\nType=Application\n')
    env['XDG_DATA_DIRS']=str(sessions.parent)
    greeter_config=ARTIFACTS/'regreet.toml'
    greeter_config.write_text('[background]\npath = '+json.dumps(str(greeter))+'\nfit = "Cover"\n')
    regreet=start(['regreet','--demo','--logs',str(ARTIFACTS/'regreet-detail.log'),'--config',str(greeter_config)],env,'regreet')
    wait_for(lambda:tree_has('regreet'),'ReGreet did not open')
    sp.run(['swaymsg','[app_id="regreet"] fullscreen enable'],env=env,check=True,stdout=sp.DEVNULL)
    time.sleep(1)
    sp.run(['grim',str(ARTIFACTS/'regreet-background.png')],env=env,check=True)
    _,size,_,pixels=sp.check_output(['grim','-t','ppm','-'],env=env).split(b'\n',3)
    w,h=map(int,size.split());at=(40*w+40)*3
    # GTK/GStreamer color conversion can shift channels slightly. This tolerance
    # distinguishes the selected blue image from the default gray background.
    actual=tuple(pixels[at:at+3])
    assert all(abs(a-b)<=20 for a,b in zip(actual,(24,110,175))), actual
    assert regreet.poll() is None
    stop(regreet)
    # Real session-lock protocol readiness confirms the locker loaded and locked
    # every output of the private compositor. Never lock the user's session.
    read_fd,write_fd=os.pipe()
    log=open(ARTIFACTS/'swaylock.log','wb');logs.append(log)
    locker=sp.Popen(['swaylock','--image',str(lock),'--ready-fd',str(write_fd)],env=env,
                    pass_fds=(write_fd,),stdout=log,stderr=log,start_new_session=True)
    processes.append(locker);os.close(write_fd)
    assert select.select([read_fd],[],[],15)[0], 'swaylock did not become ready'
    assert os.read(read_fd,32), 'swaylock exited before locking'
    os.close(read_fd);stop(locker)
    print(json.dumps({'result':'passed','checks':['real swaylock ready','ReGreet background pixels','source deletion'], 'artifacts':str(ARTIFACTS)}))
finally:
    for proc in reversed(processes):stop(proc)
    if accounts:
        accounts.communicate('\n',timeout=5)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
