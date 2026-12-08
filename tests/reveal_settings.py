#!/usr/bin/env python3
"""Exercise window reveal controls, persistence and compact Effects layout."""
import json,os,subprocess as sp,time
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,ROOT,png,start,stop,wait_for,processes,logs

env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_STATE_HOME=str(ARTIFACTS/'state'),
         XDG_CONFIG_HOME=str(ARTIFACTS/'config'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='gles2')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE'):env.pop(key,None)
if 'BALLPAPER_TEST_BIN' in os.environ:env.pop('BALLPAPER_LIBRARY_ASSETS_DIR',None)
settings=ARTIFACTS/'config/ballpaper/transitions.json'
def keys(*args):sp.run(['wtype','-s','100',*args,'-s','80'],env=env,check=True)
def save():
    keys('-M','ctrl','-k','s','-m','ctrl');return json.loads(settings.read_text())
def shot(name):sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
def preview_visible():
    raw=sp.check_output(['grim','-o','HEADLESS-1','-t','ppm','-'],env=env)
    pixels=raw.split(b'\n',3)[3];i=(310*1440+500)*3
    return tuple(pixels[i:i+3])==(40,210,70)
try:
    png(LIBRARY/'green.png',320,200,lambda x,y:(40,210,70))
    settings.parent.mkdir(parents=True)
    # Existing installations acquire the gentle defaults without a migration.
    settings.write_text(json.dumps(dict(version=1,effect='wipe',direction='up',duration_ms=1500,preview_interval_ms=3000)))
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1440x1000\nseat seat0 fallback true\nfocus_follows_mouse no\nfor_window [app_id="ballpaper"] border none\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'Compositor failed')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    pointer=sp.Popen([str(ROOT/'build/pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
    def click(x,y):
        for command in (f'move {x} {y} 1440 1000','click'):
            pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
        time.sleep(.1)
    app=start([str(BIN/'ballpaper'),'--effects','--directory',str(LIBRARY)],env,'app')
    time.sleep(.7);click(1320,130);shot('window-reveal-defaults')
    saved=save();assert (saved['window_reveal_start_percent'],saved['window_reveal_duration_ms'])==(70,900)
    # Both pointer controls must persist independently of the effect's timing.
    click(1228,214);click(1392,306);saved=save()
    assert (saved['window_reveal_start_percent'],saved['window_reveal_duration_ms'])==(65,1000),saved
    assert (saved['effect'],saved['direction'],saved['duration_ms'])==('wipe','up',1500)
    keys('-k','Down','-k','Left');click(1190,958);saved=save() # Revert unsaved timing.
    assert (saved['window_reveal_start_percent'],saved['window_reveal_duration_ms'])==(65,1000)
    # The dedicated page's Reset leaves the selected effect intact.
    click(250,958);saved=save()
    assert (saved['window_reveal_start_percent'],saved['window_reveal_duration_ms'])==(70,900)
    assert (saved['effect'],saved['duration_ms'])==('wipe',1500)
    keys('-k','Down','-k','Right');saved=save();stop(app)
    app=start([str(BIN/'ballpaper'),'--effects','--directory',str(LIBRARY)],env,'reopened')
    time.sleep(.6);click(1320,130)
    assert save()==saved,'Window timing did not survive reopening'
    # Fit controls and explanatory text in the existing 720x540 minimum size.
    sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    time.sleep(.3);shot('window-reveal-compact')
    click(672,214);click(508,306);saved=save()
    assert (saved['window_reveal_start_percent'],saved['window_reveal_duration_ms'])==(70,900),saved
    click(270,166);wait_for(preview_visible,'Library preview did not resume after window settings');shot('effects-compact')
    # The new small button must not intercept the effect menu directly below it.
    click(320,170);shot('effects-menu-compact');keys('-k','Escape')
    print(json.dumps({'result':'passed','artifacts':str(ARTIFACTS)},indent=2),flush=True)
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
