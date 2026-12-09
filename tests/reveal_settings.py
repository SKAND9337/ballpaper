#!/usr/bin/env python3
"""Exercise shared Library/Wallhaven effects and reveal controls, including compact UI."""
import json,os,subprocess as sp,time
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,ROOT,png,start,stop,wait_for,processes,logs

env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_STATE_HOME=str(ARTIFACTS/'state'),
         XDG_CONFIG_HOME=str(ARTIFACTS/'config'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER=os.environ.get('BALLPAPER_TEST_RENDERER','gles2'),
         HTTPS_PROXY='http://127.0.0.1:1',https_proxy='http://127.0.0.1:1')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE'):env.pop(key,None)
if 'BALLPAPER_TEST_BIN' in os.environ:env.pop('BALLPAPER_LIBRARY_ASSETS_DIR',None)
settings=ARTIFACTS/'config/ballpaper/transitions.json'
def keys(*args):
    sp.run(['wtype','-s','100',*args,'-s','80'],env=env,check=True)
    time.sleep(.4)
def saved():return json.loads(settings.read_text())
def shot(name):sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
try:
    png(LIBRARY/'green.png',320,200,lambda x,y:(40,210,70))
    settings.parent.mkdir(parents=True)
    settings.write_text(json.dumps(dict(version=1,effect='wipe',direction='up',duration_ms=1500,preview_interval_ms=3000)))
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1440x1000\nseat seat0 fallback true\nfocus_follows_mouse no\nfor_window [app_id="ballpaper"] border none\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'Compositor failed')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    pointer=sp.Popen([str(BIN/'pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
    def click(x,y):
        for command in (f'move {x} {y} 1440 1000','click'):
            pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
        time.sleep(.3)
    app=start([str(BIN/'ballpaper'),'--directory',str(LIBRARY)],env,'app')
    time.sleep(.8);shot('library-toolbar')
    click(1330,145);shot('window-reveal')
    click(1228,312);click(1380,394)
    assert (saved()['window_reveal_start_percent'],saved()['window_reveal_duration_ms'])==(65,1000)
    assert (saved()['effect'],saved()['direction'],saved()['duration_ms'])==('wipe','up',1500)
    keys('-k','Escape');click(520,145);click(1380,312);click(600,358)
    assert (saved()['duration_ms'],saved()['direction'])==(1600,'down')
    shot('library-effects')
    # At this width the catalogue has five columns; Spinning slats is index 6.
    click(580,455)
    assert (saved()['effect'],saved()['duration_ms'])==('slat-turn',3400),saved()
    assert (saved()['window_reveal_start_percent'],saved()['window_reveal_duration_ms'])==(65,1000)
    for view in range(1,9):
        keys('-k',str(view));click(520,145);click(1380,312);keys('-k','Escape')
        assert saved()['effect']=='slat-turn' and saved()['duration_ms']==3400+view*100
    # Wallhaven uses exactly the same controls, without needing a network response.
    click(70,172);time.sleep(.3);click(520,145);click(1228,312);keys('-k','Escape')
    assert saved()['effect']=='slat-turn' and saved()['duration_ms']==4100
    click(1330,145);click(1380,394);keys('-k','Escape')
    assert saved()['window_reveal_duration_ms']==1100
    shot('wallhaven-toolbar');click(70,128)
    before=saved();keys('-k','Escape');wait_for(lambda:app.poll() is not None,'App did not close')
    app=start([str(BIN/'ballpaper'),'--directory',str(LIBRARY)],env,'reopened');time.sleep(.7)
    # Fan survives reopening: advancing once wraps to Slices, rather than Depth.
    keys('-k','Tab')
    assert json.loads(settings.with_name('picker.json').read_text())['view']=='slices'
    keys('-k','8')
    click(1330,145);click(1380,394)
    assert saved()['window_reveal_duration_ms']==before['window_reveal_duration_ms']+100
    click(300,510)
    assert (saved()['window_reveal_start_percent'],saved()['window_reveal_duration_ms'])==(70,900)
    assert saved()['effect']=='slat-turn' and saved()['duration_ms']==4100
    keys('-k','Escape')
    sp.run(['swaymsg','[app_id="ballpaper"] fullscreen disable, floating enable, resize set width 720 px height 540 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    time.sleep(.3);shot('library-compact');click(620,145);shot('window-reveal-compact')
    click(660,312);assert saved()['window_reveal_start_percent']==75
    keys('-k','Page_Down');shot('window-reveal-compact-scrolled')
    click(660,254);assert saved()['window_reveal_duration_ms']==1000
    keys('-k','Escape');click(450,145);keys('-k','Page_Down');keys('-k','Page_Down');shot('effects-compact-scrolled')
    # Two columns: index 6 is row 3, now at y=248 after scrolling 280 px.
    click(325,265);assert saved()['effect']=='slat-turn',saved()
    # Global Effects reset must preserve timing moved to Library.
    keys('-k','F4','-k','Return');shot('effect-editor-before-reset');click(250,498);keys('-M','ctrl','s','-m','ctrl');shot('effect-editor-after-reset')
    assert saved()['effect']=='crossfade',saved()
    assert (saved()['window_reveal_start_percent'],saved()['window_reveal_duration_ms'])==(75,1000)
    print(json.dumps({'result':'passed','artifacts':str(ARTIFACTS)},indent=2),flush=True)
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
