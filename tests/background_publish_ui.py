#!/usr/bin/env python3
"""Manual login publication UI, using an installed package and private Sway."""
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess as sp
import time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, ROOT, png, start, start_keyboard, stop, wait_for, processes, logs

env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
         XDG_STATE_HOME=str(ARTIFACTS/"state ' $ test"),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='pixman',LIBGL_ALWAYS_SOFTWARE='1',
         BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','UMBRIEL_SOCKET','NIRI_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','DBUS_SESSION_BUS_ADDRESS'):
    env.pop(key,None)
helpers=ARTIFACTS/'helpers';helpers.mkdir()
marker=ARTIFACTS/'authentication-started'
for name in ('sudo','pkexec'):
    fake=helpers/name
    fake.write_text('#!'+shutil.which('sh')+'\necho unexpected > '+shlex.quote(str(marker))+'\nexit 1\n')
    fake.chmod(0o700)
env['PATH']=str(helpers)+':'+env['PATH']
def keys(*args):sp.run(['wtype','-s','150',*args,'-s','150'],env=env,check=True)
def shot(name):sp.run(['grim',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
try:
    config=ARTIFACTS/'sway.conf'
    config.write_text('output HEADLESS-1 mode 1280x900\nseat seat0 fallback true\nfocus_follows_mouse no\ndefault_border none\n')
    start(['sway','-c',str(config)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No compositor')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')));start_keyboard(env)
    image=LIBRARY/'login image.png';png(image,120,80,lambda x,y:(40,110,170))
    sp.run([str(BIN/'ballpaperctl'),'backgrounds','enable','greeter'],env=env,check=True,stdout=sp.DEVNULL)
    app=start([str(BIN/'ballpaper'),'--windowed','--directory',str(LIBRARY)],env,'picker');time.sleep(1)
    sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    keys('-k','Menu','-k','End','-k','Return','-k','Home','-k','Down','-k','Return')
    state=Path(env['XDG_STATE_HOME'])/'ballpaper/backgrounds'
    wait_for(lambda:list(state.glob('greeter-*.png')),'No prepared image')
    time.sleep(.5);shot('login-command-compact')
    pointer=sp.Popen([str(ROOT/'build/pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
    def point(command):
        pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok';time.sleep(.15)
    def click(x,y):point(f'move {x} {y} 1280 900');point('click')
    click(450,298)
    def copied():
        result=sp.run(['wl-paste','--no-newline'],env=env,text=True,capture_output=True,timeout=3)
        return result.stdout if result.returncode==0 and result.stdout.startswith('sudo -- ') else None
    command=wait_for(copied,'Copy command did not reach the clipboard')
    args=shlex.split(command)
    assert args[:2]==['sudo','--'] and Path(args[2]).name=='ballpaper-greeter-publish' and args[3]=='--publish'
    assert Path(args[4]).is_file() and not marker.exists(), 'UI launched authentication'
    shot('login-command-copied')
    # The configuration is reachable directly from Displays, including compact windows.
    click(70,160);click(552,99);shot('displays-lock-login-compact')
    point('move 450 350 1280 900');point('wheel 100');time.sleep(.3)
    shot('displays-lock-login-bottom')
    # The saved command is available again after leaving its page.
    sp.run(['wl-copy','--clear'],env=env,check=True)
    click(450,443);time.sleep(.3);click(450,298)
    assert wait_for(copied,'Prepared command was not recoverable')==command
    shot('login-command-returned')
    assert not marker.exists() and app.poll() is None
    print(json.dumps({'result':'passed','checks':['manual command UI','clipboard quoting','no authentication launched','Displays navigation'], 'artifacts':str(ARTIFACTS)}))
finally:
    for proc in reversed(processes):stop(proc)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
