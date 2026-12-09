#!/usr/bin/env python3
"""App backdrop sources stay independent of browsing and follow applied wallpapers."""
import json
import os
import subprocess as sp
import time
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,png,start,stop,wait_for,processes,logs

env=dict(os.environ,HOME=str(ARTIFACTS),XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
         XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',
         WLR_RENDERER='gles2',LIBGL_ALWAYS_SOFTWARE='1')
for k in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','DBUS_SESSION_BUS_ADDRESS'):env.pop(k,None)
settings=ARTIFACTS/'config/ballpaper/appearance.json'
red=(220,40,30);blue=(30,70,220);green=(30,210,70)
def keys(*args):sp.run(['wtype','-s','120',*args,'-s','120'],env=env,check=True)
def ctl(*args):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,args)],env=env))
def pixel():
    data=sp.check_output(['grim','-o','HEADLESS-1','-t','ppm','-'],env=env)
    _,size,_,pixels=data.split(b'\n',3);w,h=map(int,size.split())
    return tuple(pixels[(700*w+500)*3:(700*w+500)*3+3])
def shows(color):return all(abs(a-round(b*.55+tint*.45))<=3 for a,b,tint in zip(pixel(),color,(21,25,31)))
def save():keys('-M','ctrl','s','-m','ctrl');return json.loads(settings.read_text())
def open_app(name):
    app=start([str(BIN/'ballpaper'),'--appearance','--directory',str(LIBRARY)],env,name);time.sleep(.7);return app
def close_app(app):keys('-k','Escape','-k','Escape');wait_for(lambda:app.poll() is not None,'App did not close')
try:
    png(LIBRARY/'00-unapplied.png',96,64,lambda x,y:red)
    png(LIBRARY/'01-unapplied.png',96,64,lambda x,y:(200,200,20))
    desktop=ARTIFACTS/'desktop.png';custom=ARTIFACTS/'custom image.png';replacement=ARTIFACTS/'replacement.png'
    for path,color in [(desktop,blue),(custom,red),(replacement,green)]:png(path,96,64,lambda x,y,c=color:c)
    broken=ARTIFACTS/'broken.png';broken.write_bytes(b'not an image')
    settings.parent.mkdir(parents=True)
    settings.write_text(json.dumps(dict(background_opacity=100,backdrop='desktop')))
    (settings.parent/'transitions.json').write_text(json.dumps(dict(effect='instant')))
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1440x1000\nseat seat0 fallback true\nfocus_follows_mouse no\ndefault_border none\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No compositor')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'No daemon')
    ctl('apply',desktop)
    app=open_app('desktop-backdrop')
    wait_for(lambda:shows(blue),'Backdrop used library selection instead of applied wallpaper')
    keys('-k','Escape','-k','Right','-k','F3')
    wait_for(lambda:shows(blue),'Browsing changed the desktop backdrop')
    ctl('apply',replacement)
    wait_for(lambda:shows(green),'Open app kept previous applied wallpaper')
    # Custom is independently chosen through its own path editor.
    keys('b');keys('i');keys('~/custom image.png','-k','Return')
    wait_for(lambda:shows(red),'Custom image was not loaded')
    state=save();assert state['backdrop']=='custom' and state['backdrop_path']==str(custom)
    ctl('apply',desktop);time.sleep(1.2)
    assert shows(red),'Applying a wallpaper replaced custom backdrop'
    keys('i');keys(str(broken),'-k','Return');time.sleep(.5)
    assert shows(red),'Invalid image replaced custom backdrop'
    keys('-k','Escape');assert save()==state,'Invalid custom image was saved'
    close_app(app);app=open_app('custom-reopened')
    wait_for(lambda:shows(red),'Custom image did not persist')
    # None removes the app image while preserving panel opacity.
    keys('b');wait_for(lambda:pixel()==(21,25,31),'None retained a backdrop image')
    assert save()['backdrop']=='none'
    close_app(app);app=open_app('none-reopened')
    wait_for(lambda:pixel()==(21,25,31),'None did not persist')
    keys('b');wait_for(lambda:shows(blue),'Returning to Desktop did not use latest wallpaper')
    ctl('stop');wait_for(lambda:pixel()==(21,25,31),'Stopped wallpaper remained as app backdrop')
    keys('b');keys('i')
    sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px'],env=env,check=True,stdout=sp.DEVNULL)
    time.sleep(.3)
    # Re-entering the editor scrolls its actions into view on the compact layout.
    keys('-k','Escape','i')
    sp.run(['grim',str(ARTIFACTS/'compact-custom-image.png')],env=env,check=True)
    keys('-k','Escape');close_app(app)
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS))))
except Exception:
    print('Observed pixel:',pixel(),flush=True)
    print('Wallpaper status:',ctl('status'),flush=True)
    sp.run(['grim',str(ARTIFACTS/'failure.png')],env=env,check=True)
    raise
finally:
    for p in reversed(processes):stop(p)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
