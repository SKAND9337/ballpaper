#!/usr/bin/env python3
"""Current wallpaper actions across displays and a gallery context menu with a fixed target."""
import json, os, subprocess as sp, time
from settings_io import read_data, write_data
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, png, start, start_keyboard, stop, wait_for, processes, logs

env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
         XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='2',WLR_RENDERER='pixman',
         LIBGL_ALWAYS_SOFTWARE='1',BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),
         HTTPS_PROXY='http://127.0.0.1:1',https_proxy='http://127.0.0.1:1',DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','DBUS_SESSION_BUS_ADDRESS'):env.pop(key,None)
prefs=ARTIFACTS/'config/ballpaper';prefs.mkdir(parents=True)
cache=ARTIFACTS/'cache/ballpaper/wallhaven-media';cache.mkdir(parents=True)
paths=[]
for i,colour in enumerate([(25,175,70),(45,80,210),(210,55,35)]):
    item_id=f'abc12{i+3}';path=cache/f'wallhaven-{item_id}.png';paths.append(path)
    png(path,240,160,lambda x,y,c=colour:c)
    write_data(path.with_suffix('.png.source.json'),dict(provider='Wallhaven',cache=True,
        download=f'https://w.wallhaven.cc/full/ab/{path.name}',page=f'https://wallhaven.cc/w/{item_id}',
        wallpaper=dict(id=item_id,provider='Wallhaven',resolution='240x160',purity='sfw')))
folders=[ARTIFACTS/name for name in ('display-one','display-two','gallery-saves')]
for folder in folders:folder.mkdir()
def bucket(name,folder,members=[]):return dict(name=name,members=list(map(str,members)),folders=[str(folder)],interval_seconds=0,order='name')
write_data(prefs/'buckets.toml',dict(version=1,active_bucket='all',directory=str(LIBRARY),workspaces={},
    outputs={'HEADLESS-1':'first','HEADLESS-2':'second'},buckets={
        'all':dict(name='All wallpapers',members=[],interval_seconds=0,order='shuffle'),
        'first':bucket('First display',folders[0]),'second':bucket('Second display',folders[1]),
        'gallery':bucket('Gallery actions',folders[2],paths[:2])}))
def ctl(*args):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,args)],env=env))
def assignments():return {row['name']:(row.get('current') or {}).get('path') for row in ctl('status')['outputs']}
def keys(*args):sp.run(['wtype','-s','100',*args,'-s','150'],env=env,check=True)
def shot(name):sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
def favorite(path):return read_data(prefs/'library.toml')['items'].get(str(path),{}).get('favorite',False)
try:
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1280x900 position 0 0\noutput HEADLESS-2 mode 1280x900 position 1280 0\nseat seat0 fallback true\nfocus_follows_mouse no\ndefault_border none\nfocus output HEADLESS-1\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No compositor')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')));start_keyboard(env)
    start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'No daemon')
    for i in range(2):ctl('apply',paths[i],'--output',f'HEADLESS-{i+1}')
    wait_for(lambda:assignments()=={'HEADLESS-1':str(paths[0]),'HEADLESS-2':str(paths[1])},'Images did not reach both displays')
    shown=ctl('current')['wallpapers'];assert len(shown)==2 and {r['bucket'] for r in shown}=={'first','second'}
    ambiguous=sp.run([str(BIN/'ballpaperctl'),'current','favorite'],env=env,capture_output=True,text=True)
    assert ambiguous.returncode and 'Specify an OUTPUT' in ambiguous.stderr
    assert all(not list(folder.iterdir()) for folder in folders)
    assert ctl('current','favorite','HEADLESS-2')['wallpapers'][0]['path']==str(folders[1]/paths[1].name)
    assert favorite(folders[1]/paths[1].name)
    assert ctl('current','download','HEADLESS-1')['wallpapers'][0]['path']==str(folders[0]/paths[0].name)
    ctl('buckets','activate','gallery') # Library bucket differs from both displayed assignments.
    sp.run(['swaymsg','focus output HEADLESS-1'],env=env,check=True,stdout=sp.DEVNULL)
    app=start([str(BIN/'ballpaper'),'--windowed','--directory',str(LIBRARY)],env,'app');time.sleep(1)
    pointer=sp.Popen([str(BIN/'pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
    def point(command):
        pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok';time.sleep(.12)
    def click(x,y,button='click'):point(f'move {x} {y} 1280 900');point(button)
    click(75,160);time.sleep(.6);shot('current-wallpapers')
    # A rotation after opening the view must not retarget the action being reviewed.
    ctl('apply',paths[2],'--output','HEADLESS-1');wait_for(lambda:assignments()['HEADLESS-1']==str(paths[2]),'Replacement did not apply')
    click(1218,285);wait_for(lambda:favorite(folders[0]/paths[0].name),'Current view saved into the wrong bucket or retargeted after rotation')
    assert not (folders[0]/paths[2].name).exists() and not list(folders[2].iterdir())
    click(1190,100);time.sleep(.5);shot('current-refreshed')
    click(800,285);wait_for(lambda:(folders[0]/paths[2].name).exists(),'Current Download did not keep the refreshed image')
    click(350,285);time.sleep(.5);shot('current-details')
    click(1110,40);time.sleep(.5)
    sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    time.sleep(.3);shot('current-compact');keys('-k','Page_Down');shot('current-compact-scrolled')
    sp.run(['swaymsg','[app_id="ballpaper"] floating disable'],env=env,check=True,stdout=sp.DEVNULL);time.sleep(.3)
    click(75,125);time.sleep(.8);shot('gallery-before-menu')
    before=assignments();click(450,350,'right-click');shot('context-menu')
    point('move 1050 350 1280 900');shot('context-target-held');keys('-k','End','-k','Up','-k','Up','-k','Return')
    wait_for(lambda:(folders[2]/paths[0].name).exists(),'Context menu lost its captured image')
    assert favorite(folders[2]/paths[0].name) and not (folders[2]/paths[1].name).exists()
    assert assignments()==before,'Right-click or saving changed the displayed wallpaper'
    # The first click dismisses the context menu. The next click applies the card.
    click(450,350,'right-click');click(450,600);assert assignments()==before
    click(450,600)
    wait_for(lambda:all(path==str(paths[1]) for path in assignments().values()),'Clicking the wallpaper did not apply it')
    click(75,160);click(435,99);time.sleep(.5)
    click(1104,332)
    wait_for(lambda:any(row['name']=='HEADLESS-1' and row['locked'] for row in ctl('status')['outputs']),
             'Display Controls lock glyph did not lock the selected display')
    click(1008,332)
    wait_for(lambda:assignments()=={'HEADLESS-1':str(paths[2]),'HEADLESS-2':str(paths[1])},
             'Previous glyph did not change just the selected display')
    click(1056,332)
    wait_for(lambda:all(path==str(paths[1]) for path in assignments().values()),
             'Next glyph did not return to the later wallpaper')
    shot('display-controls')
    click(580,99)
    policy_path=prefs/'playback.toml'
    def policy():return read_data(policy_path)
    click(1205,166);wait_for(lambda:policy()['deduplicate_audio'] is False,'Video audio Off button failed')
    click(1145,219);wait_for(lambda:policy()['pause_on_battery'],'Video pause On button failed')
    click(1145,270);wait_for(lambda:policy()['mute_on_battery'],'Video mute On button failed')
    click(1205,367);keys('63','-k','Return')
    wait_for(lambda:policy()['pause_below_percent']==63,'Typing a battery threshold did not save')
    click(1205,367);keys('101','-k','Return')
    assert policy()['pause_below_percent']==63,'Out-of-range threshold was accepted'
    keys('-k','Escape')
    point('move 500 368 1280 900');point('down')
    point('move 925 368 1280 900')
    assert policy()['pause_below_percent']==63,'Dragging saved the policy before release'
    point('up')
    wait_for(lambda:policy()['pause_below_percent']==75,'Slider release did not save its value')
    shot('video-wallpaper')
    click(1110,40);shot('current-displays-return')
    assert app.poll() is None
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS),checks=['multi-display CLI selection','original assignment bucket','current image snapshots','compact current view','context target held across hover','dismiss without apply'])),flush=True)
except Exception:
    if 'WAYLAND_DISPLAY' in env:shot('failure')
    raise
finally:
    for proc in reversed(processes):stop(proc)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
