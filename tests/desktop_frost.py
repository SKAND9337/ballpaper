#!/usr/bin/env python3
"""Frozen desktop capture, output transforms, opt-in and layout reuse under private Sway."""
import json
import os
import subprocess as sp
import time
from settings_io import write_data
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, png, start, stop, wait_for, processes, logs, start_keyboard

env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
           XDG_STATE_HOME=str(ARTIFACTS/'state'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
           BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'), WLR_BACKENDS='headless',
           WLR_HEADLESS_OUTPUTS='2', WLR_RENDERER='pixman', LIBGL_ALWAYS_SOFTWARE='1')
for key in ('WAYLAND_DISPLAY', 'DISPLAY', 'SWAYSOCK', 'UMBRIEL_SOCKET', 'NIRI_SOCKET',
            'HYPRLAND_INSTANCE_SIGNATURE', 'DBUS_SESSION_BUS_ADDRESS'):
    env.pop(key, None)
views = ('slices', 'depth', 'wall', 'hex', 'sandy', 'hand', 'collection', 'fan', 'globe')
prefs = ARTIFACTS/'config/ballpaper'
prefs.mkdir(parents=True)
def sway(*args):
    return sp.check_output(['swaymsg', *args], env=env)
def settings(enabled=None):
    config = dict(version=1, directory=str(LIBRARY), height_percent=35,
                  layouts={view:dict(height_percent=35) for view in views})
    if enabled is not None: config['desktop_frost'] = enabled
    write_data(prefs/'layer.toml', config)
def frame(output='HEADLESS-2'):
    data=sp.check_output(['grim', '-o', output, '-t', 'ppm', '-'],env=env)
    _,size,_,pixels=data.split(b'\n',3)
    w,h=map(int,size.split())
    return w,h,pixels
def corners(image):
    w,h,pixels=image
    return [tuple(pixels[(y*w+x)*3:(y*w+x)*3+3])
            for x,y in ((40,40),(w-41,40),(40,h-41),(w-41,h-41))]
def close(app):
    sp.run(['wtype','-k','Escape'],env=env,check=True)
    wait_for(lambda:app.poll() is not None,'Picker did not close')
    assert app.returncode==0
def launch(name, enabled, explicit=True, debug=False):
    settings(enabled)
    command=[str(BIN/'ballpaper'),'--layer','--view','depth','--directory',str(LIBRARY)]
    if explicit:command+=['--output','HEADLESS-2']
    return start(command,dict(env,WAYLAND_DEBUG='client') if debug else env,name)
def frosted(expected, upper_only=False):
    actual=corners(frame())
    if upper_only:actual=actual[:2]
    return all(abs(a-round(b*.62))<=3 for colour,base in zip(actual,expected) for a,b in zip(colour,base))

try:
    for i in range(5):png(LIBRARY/f'{i}.png',96,64,lambda x,y,i=i:(40+i*35,130,80))
    # Asymmetric quadrants reveal rotation, flipping, channel swaps and output mixups.
    desktop=ARTIFACTS/'desktop.png'
    colours=((220,40,30),(30,190,70),(35,80,210),(210,170,30))
    png(desktop,800,600,lambda x,y:colours[(y>=300)*2+(x>=400)])
    config=ARTIFACTS/'sway.conf'
    config.write_text('output HEADLESS-1 mode 800x600 pos 0 0 bg #123456 solid_color\n'
                      f'output HEADLESS-2 mode 800x600 pos 800 0 bg {desktop} stretch\n'
                      'seat seat0 fallback true\nfocus_follows_mouse no\n')
    start(['sway','-c',str(config)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No compositor')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    start_keyboard(env)
    sway('focus','output','HEADLESS-2')
    wait_for(lambda:corners(frame())==list(colours),'Desktop did not settle')

    # Missing setting and explicit false must issue no screen capture requests.
    for enabled in (None,False):
        name='off-'+str(enabled)
        app=launch(name,enabled,debug=True);time.sleep(.7)
        assert app.poll() is None and corners(frame())==list(colours)
        close(app)
        assert '.capture_output(' not in (ARTIFACTS/(name+'.log')).read_text()

    timings=[]
    for transform in ('normal','90','180','270','flipped','flipped-90','flipped-180','flipped-270'):
        sway('output','HEADLESS-2','transform',transform)
        time.sleep(.15)
        expected=corners(frame())
        name='frost-'+transform
        before=time.monotonic();app=launch(name,True,debug=True)
        wait_for(lambda:frosted(expected),f'Frost wrong on {transform}')
        timings.append(round((time.monotonic()-before)*1000))
        assert app.poll() is None
        close(app)

    # Automatic output selection must use the chosen output, not the first one.
    sway('output','HEADLESS-2','transform','normal')
    sway('output','HEADLESS-2','scale','1.25');time.sleep(.2)
    sway('focus','output','HEADLESS-2');expected=corners(frame())
    app=launch('all-layouts',True,explicit=False,debug=True)
    wait_for(lambda:frosted(expected),'Automatic placement or fractional scale failed')
    first=frame('HEADLESS-1')
    assert corners(first)==[(18,52,86)]*4,'Frost appeared on the wrong output'
    # Change the real desktop while the cached frost is open; it must stay frozen.
    sway('output','HEADLESS-2','bg','#ffffff','solid_color')
    for index,view in enumerate(views):
        sp.run(['wtype','-k',str(index+1)],env=env,check=True)
        time.sleep(.25)
        # Fan deliberately overflows the lower band; the upper corners remain exposed.
        assert frosted(expected,upper_only=True),f'{view} lost or refreshed its backdrop'
    sp.run(['grim','-o','HEADLESS-2',str(ARTIFACTS/'frost-globe.png')],env=env,check=True)
    close(app)
    trace=(ARTIFACTS/'all-layouts.log').read_text()
    assert trace.count('.capture_output(')==2,'Layout changes recaptured the desktop'
    assert trace.count('Desktop frost prepared')==1,'Layout changes reran the blur'
    wait_for(lambda:corners(frame())==[(255,255,255)]*4,'Closing left a stale desktop overlay')

    # Include an actual application, then remove it underneath the frozen layer.
    write_data(prefs/'appearance.toml',dict(version=1,background_opacity=100,frosting=0,glass_buttons=False))
    window=start([str(BIN/'ballpaper'),'--windowed','--directory',str(LIBRARY)],env,'desktop-window')
    wait_for(lambda:corners(frame())!=[(255,255,255)]*4,'Underlying app did not appear')
    time.sleep(.5)
    app=launch('window-frost',True)
    wait_for(lambda:'Desktop frost prepared' in (ARTIFACTS/'window-frost.log').read_text(),'Window capture failed')
    time.sleep(.2)
    frozen=frame();w,h,data=frozen
    assert corners(frozen)[:2]!=[(158,158,158)]*2,'Captured wallpaper instead of the application'
    stop(window);time.sleep(.2)
    assert frame()[2][:w*100*3]==data[:w*100*3],'Captured application was not frozen'
    sp.run(['grim','-o','HEADLESS-2',str(ARTIFACTS/'frost-window.png')],env=env,check=True)
    close(app)
    wait_for(lambda:corners(frame())==[(255,255,255)]*4,'Closing did not reveal the actual desktop')
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS),
        startup_observed_ms=timings,checks=['opt-in','all transforms','fractional scale',
        'automatic output','nine layouts','frozen desktop','open windows','one blur','cleanup'])),flush=True)
except Exception:
    try:
        print('Failure corners:',corners(frame()),flush=True)
        sp.run(['grim','-o','HEADLESS-2',str(ARTIFACTS/'failure.png')],env=env,check=True)
    except Exception:
        pass
    raise
finally:
    for proc in reversed(processes):stop(proc)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
