#!/usr/bin/env python3
"""Globe rendering, panning, zoom and click/drag separation on private headless Sway."""
import colorsys
import json
import math
import os
import struct
import subprocess as sp
import time
from pathlib import Path
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, png, start, start_keyboard, stop, wait_for, processes, logs
from settings_io import write_data

env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
           XDG_STATE_HOME=str(ARTIFACTS/'state'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
           WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='1', WLR_RENDERER='pixman',
           LIBGL_ALWAYS_SOFTWARE='1', BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'))
for key in ('WAYLAND_DISPLAY', 'DISPLAY', 'SWAYSOCK', 'NIRI_SOCKET', 'UMBRIEL_SOCKET',
            'HYPRLAND_INSTANCE_SIGNATURE', 'DBUS_SESSION_BUS_ADDRESS'):
    env.pop(key, None)

def ctl(*args):
    return json.loads(sp.check_output([str(BIN/'ballpaperctl'), *map(str, args)], env=env))

def current():
    output = ctl('status')['outputs'][0]
    return output['current']['path'] if output['current'] and not output['pending'] else None

def keys(*args):
    sp.run(['wtype', '-s', '100', *args, '-s', '100'], env=env, check=True)

def point(command):
    pointer.stdin.write(command+'\n'); pointer.stdin.flush()
    assert pointer.stdout.readline().strip() == 'ok'
    time.sleep(.08)

def move(x, y):
    point(f'move {x} {y} 1280 720')

def frame():
    raw = sp.check_output(['grim', '-o', 'HEADLESS-1', '-t', 'ppm', '-'], env=env)
    return raw.split(b'\n', 3)[3]

def shot(name):
    sp.run(['grim', '-o', 'HEADLESS-1', str(ARTIFACTS/(name+'.png'))], env=env, check=True)

def difference(a, b):
    return sum(abs(a[i]-b[i]) > 12 for i in range(0, len(a), 19))

try:
    for i in range(50):
        # Distinct colours plus an asymmetric landscape to make every axis observable.
        color = (55+(i*43)%180, 60+(i*71)%170, 65+(i*97)%170)
        png(LIBRARY/f'{i:02}.png', 320, 180,
            lambda x,y,c=color: c if y < 90+(x//30%3)*14 else tuple(v//2 for v in c))
    background = ARTIFACTS/'background.png'
    png(background, 64, 64, lambda x,y: (5, 7, 9))
    conf = ARTIFACTS/'sway.conf'
    conf.write_text('output HEADLESS-1 mode 1280x720\nseat seat0 fallback true\n'
                    'focus_follows_mouse no\ndefault_border none\n')
    start(['sway', '-c', str(conf)], env, 'sway')
    env['WAYLAND_DISPLAY'] = wait_for(lambda: next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()), None), 'Sway failed')
    env['SWAYSOCK'] = str(next(RUNTIME.glob('sway-ipc.*.sock')))
    start_keyboard(env)
    pointer = sp.Popen([str(BIN/'pointer-test-driver'), 'HEADLESS-1'], env=env,
                      stdin=sp.PIPE, stdout=sp.PIPE, text=True, start_new_session=True)
    processes.append(pointer)
    assert pointer.stdout.readline().strip() == 'ready'
    move(20, 20)
    start([str(BIN/'ballpaperd')], env, 'daemon')
    wait_for(lambda: (RUNTIME/'ballpaper.sock').exists(), 'Daemon failed')
    ctl('apply', background)
    wait_for(lambda: current() == str(background), 'Baseline failed')
    settings = ARTIFACTS/'config/ballpaper/layer.toml'
    settings.parent.mkdir(parents=True, exist_ok=True)
    write_data(settings, dict(version=1, view='globe', directory=str(LIBRARY)))

    def launch(name):
        app = start([str(BIN/'ballpaper'), '--layer', '--view', 'globe', '--directory', str(LIBRARY)], env, name)
        wait_for(lambda: frame()[(360*1280+640)*3] > 20, 'Globe did not map', timeout=30)
        time.sleep(.4)
        return app

    app = launch('globe')
    initial = frame(); shot('globe-initial')
    assert initial[:3] == bytes((5,7,9)), 'Globe painted outside its silhouette'
    for key in ('Left', 'Right', 'Up', 'Down'):
        before = frame()
        keys('-P', key, '-s', '750', '-p', key)
        assert difference(before, frame()) > 400, key+' did not rotate the globe'
        assert current() == str(background), 'Arrow applied a wallpaper'
    shot('globe-rotated')
    # Drag in every direction; drag-release must remain a browse gesture.
    for dx,dy in ((180,0), (0,-200), (-160,150), (0,240)):
        move(640,360); before=frame(); point('down')
        for step in range(1,7):move(640+dx*step//6,360+dy*step//6)
        point('up')
        assert difference(before,frame()) > 400, 'Drag did not rotate'
        assert app.poll() is None and current() == str(background), 'Drag release applied wallpaper'
    shot('globe-dragged')
    for key in ('plus','plus','minus'):
        before=frame();keys('-k',key)
        assert difference(before,frame())>400,key+' did not zoom the globe'
        assert current()==str(background),'Zoom applied a wallpaper'
    shot('globe-zoomed')
    keys('-k','Escape'); wait_for(lambda: app.poll() is not None, 'Escape did not close globe')
    assert current() == str(background), 'Cancel changed wallpaper'
    move(20,20)
    app=launch('globe-click')
    move(640,360); point('click')
    wait_for(lambda: app.poll() is not None, 'Click did not finish selection')
    assert app.returncode == 0 and current() == str(LIBRARY/'00.png'), 'Click selected a rear tile or wrong wallpaper'
    ctl('apply',background); wait_for(lambda: current()==str(background),'Reset failed')
    move(20,20); app=launch('globe-enter')
    keys(*(['-k','Right']*7),'-k','Return'); wait_for(lambda: app.poll() is not None, 'Enter did not finish selection')
    assert current() == str(LIBRARY/'01.png'), 'Enter ignored the rotated front tile'
    # Two held arrows roll diagonally.
    ctl('apply',background); wait_for(lambda: current()==str(background),'Diagonal reset failed')
    move(20,20); app=launch('globe-diagonal')
    keys('-P','Up',*(['-k','Right']*10),'-p','Up','-k','Return'); wait_for(lambda: app.poll() is not None, 'Diagonal selection stalled')
    assert current() == str(LIBRARY/'41.png'), 'Held arrows did not roll diagonally'
    # Wherever the globe is turned, the facing tile is one whole, unpinched image.
    for name,key,presses,index in [('down','Down',14,20),('across','Right',21,3)]:
        ctl('apply',background);wait_for(lambda: current()==str(background),'Facing reset failed')
        move(20,20);app=launch('globe-'+name)
        keys(*(['-k',key]*presses));shot('globe-'+name)
        pixels=frame();color=(55+(index*43)%180,60+(index*71)%170,65+(index*97)%170)
        # The facing tile is about 170 px while the moons shrink the globe; sample well inside it.
        for y in range(300,421,30):
            for x in range(580,701,30):
                offset=(y*1280+x)*3;sample=pixels[offset:offset+3]
                ratios=[sample[i]/color[i] for i in range(3)]
                assert max(ratios)-min(ratios)<.035,(name,'Facing tile contains another wallpaper or a seam',x,y,list(sample))
        move(640,360);point('click');wait_for(lambda: app.poll() is not None,'Facing selection stalled')
        assert current()==str(LIBRARY/f'{index:02}.png'),'Facing tile selected the wrong image'
    ctl('apply',background);wait_for(lambda: current()==str(background),'Roll reset failed')
    move(20,20);app=launch('globe-upright')
    keys(*(['-k','Down']*35));shot('globe-upright-roll')
    pixels=frame()
    def luminance(y):
        offset=(y*1280+640)*3
        return sum(pixels[offset:offset+3])
    assert luminance(305)>1.4*luminance(415),'Half-turn brought wallpaper back upside down'
    keys('-k','Return');wait_for(lambda: app.poll() is not None,'Rolled selection stalled')
    assert current()==str(LIBRARY/'00.png'),'Rolled selection changed wallpaper identity'
    window_wallpaper=current()
    # Windowed gallery also exposes Globe and uses the same drag gesture.
    app=start([str(BIN/'ballpaper'),'--view','globe','--directory',str(LIBRARY)],env,'globe-window')
    time.sleep(1.5)
    shot('globe-window')
    before=frame();keys('-P','Up','-s','650','-p','Up')
    assert difference(before,frame())>400,'Windowed globe did not rotate'
    assert current()==window_wallpaper,'Windowed rotation applied wallpaper'
    move(733,372);before=frame();point('down')
    for step in range(1,7):move(733+step*20,372-step*12)
    point('up')
    assert difference(before,frame())>400,'Windowed drag did not rotate'
    assert current()==window_wallpaper,'Windowed drag applied wallpaper'
    shot('globe-window-rotated')
    # Windowed moons filter the same way and Backspace restores the library.
    before=frame();move(645,247);point('click');time.sleep(.3);filtered=frame()
    assert difference(before,filtered)>400,'Windowed colour moon did not filter'
    assert app.poll() is None and current()==window_wallpaper,'Windowed moon click applied a wallpaper'
    keys('-k','BackSpace');time.sleep(.3)
    assert difference(filtered,frame())>400,'Windowed Backspace did not clear the moons'
    sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    time.sleep(.3);shot('globe-compact')
    stop(app)
    app=start([str(BIN/'ballpaper'),'--settings','--view','globe','--directory',str(LIBRARY)],env,'globe-settings')
    time.sleep(1);assert app.poll() is None,'Globe settings failed to open'
    shot('globe-settings')
    stop(app)
    # Filter moons: a colour moon refilters the globe without applying, its front tile matches, Backspace clears,
    # and the wheel over the tag arc slides its moons without turning the globe.
    moons=ARTIFACTS/'moons';moons.mkdir()
    hues=((210,50,40),(40,80,210),(60,170,80),(200,170,40),(150,60,200),(40,170,190))
    for series in range(40):
        for part in range(2):
            c=hues[(series*2+part)%len(hues)]
            png(moons/f'series{series:02}-{part}.png',96,54,lambda x,y,c=c:c)
    # Mirrors moonGlobeFraction: short screens shrink the globe so the moons and their headers fit.
    ring=min(720*.38,(360-44)/1.22);orbit=ring*1.135
    def on_arc(degrees):
        a=math.radians(degrees);return int(640+orbit*math.cos(a)),int(360-orbit*math.sin(a))
    def moon_runs(pixels,start,end):
        runs,inside=[],None
        for step in range(int(abs(end-start)*4)+1):
            d=start+(end-start)*step/(abs(end-start)*4);x,y=on_arc(d);o=(y*1280+x)*3
            lit=max(pixels[o:o+3])>40
            if lit and inside is None:inside=d
            if not lit and inside is not None:runs.append((inside+d)/2);inside=None
        return runs
    def launch_moons(name):
        app=start([str(BIN/'ballpaper'),'--layer','--view','globe','--directory',str(moons)],env,name)
        wait_for(lambda: moon_runs(frame(),128,52), 'Moons did not appear', timeout=60)
        time.sleep(.4);return app
    ctl('apply',background);wait_for(lambda: current()==str(background),'Moon reset failed')
    move(20,20);app=launch_moons('globe-moons');shot('globe-moons')
    first=moon_runs(frame(),128,52)[0];mx,my=on_arc(first)
    o=(my*1280+mx)*3;moon_colour=frame()[o:o+3]
    before=frame();move(mx,my);point('click');time.sleep(.3)
    assert difference(before,frame())>400,'Colour moon did not refilter the globe'
    assert app.poll() is None and current()==str(background),'Moon click applied a wallpaper'
    shot('globe-moon-filtered')
    move(640,360);point('click');wait_for(lambda: app.poll() is not None,'Filtered selection stalled')
    chosen=Path(current()).name;c=hues[(int(chosen[6:8])*2+int(chosen[9]))%len(hues)]
    hue=lambda rgb:colorsys.rgb_to_hsv(*(v/255 for v in rgb))[0]*360
    gap=abs(hue(c)-hue(moon_colour));gap=min(gap,360-gap)
    assert gap<25,('Front tile after a colour moon is a different colour',chosen,list(moon_colour))
    ctl('apply',background);wait_for(lambda: current()==str(background),'Moon reset failed')
    move(20,20);app=launch_moons('globe-moons-clear')
    move(mx,my);point('click');time.sleep(.3);filtered=frame()
    keys('-k','BackSpace');time.sleep(.3)
    assert difference(filtered,frame())>400,'Backspace did not clear the moons'
    tags=moon_runs(frame(),136,224);assert len(tags)>4,'Tag arc is empty'
    tx,ty=on_arc(tags[len(tags)//2]);move(tx,ty);before=frame()
    point('wheel 3');time.sleep(.3);after=frame()
    assert moon_runs(after,136,224)!=tags,'Wheel did not slide the tag arc'
    centre=(360*1280+640)*3
    assert before[centre:centre+3]==after[centre:centre+3],'Wheel over the tag arc turned the globe'
    assert current()==str(background),'Moon gestures applied a wallpaper'
    # Zoomed past its moons, the globe stays inside their ring instead of drawing behind them.
    keys(*(['-k','plus']*4));time.sleep(.4);shot('globe-moons-zoomed');zoomed=frame()
    below=((360+int(ring)+24)*1280+640)*3
    assert max(zoomed[below:below+3])<30,('Zoomed globe drew outside the moon ring',list(zoomed[below:below+3]))
    assert max(zoomed[centre:centre+3])>30,'Zoomed globe vanished'
    keys('-k','Escape');wait_for(lambda: app.poll() is not None,'Moon globe did not close')
    # Exercise the library size that exposed excessive per-tile mesh work.
    for i in range(50,5000):
        (LIBRARY/f'{i:04}.png').write_bytes((LIBRARY/f'{i%50:02}.png').read_bytes())
    ctl('apply',background);wait_for(lambda: current()==str(background),'Dense reset failed')
    move(20,20);app=launch('globe-dense')
    # Newly decoded thumbnails should match the small on-screen tile size.
    def small_thumbnails():
        count=0
        for path in (ARTIFACTS/'cache/thumbnails').glob('*/*.png'):
            with path.open('rb') as file:header=file.read(24)
            if len(header)==24 and header[:8]==b'\x89PNG\r\n\x1a\n':
                w,h=struct.unpack('!II',header[16:24])
                count+=max(w,h)<=128
        return count>=1000
    wait_for(small_thumbnails,'Dense globe did not load appropriately sized thumbnails',timeout=45)
    shot('globe-dense')
    before=frame();move(640,360);point('down')
    for step in range(1,9):move(640+step*20,360-step*12)
    point('up')
    wait_for(lambda:difference(before,frame())>400,'Dense globe did not rotate')
    assert app.poll() is None and current()==str(background),'Dense drag applied wallpaper'
    shot('globe-dense-rotated')
    keys('-k','Escape');wait_for(lambda:app.poll() is not None,'Dense globe did not close')
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS),checks=[
        'four arrow directions', 'drags in every direction', 'zoom keys', 'drag never applies',
        'cancel preserves wallpaper', 'front-tile click', 'Enter follows rotated selection', 'held arrows roll diagonally', 'facing tile is one whole image',
        'upright arrival after a half-turn', 'windowed rotation and drag', 'windowed moons',
        'colour moon filters without applying', 'Backspace clears moons', 'wheel slides the tag arc', 'zoom stays inside the moons',
        '5000-image globe thumbnails, drag and cancel'])),flush=True)
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    print('Artifacts:', ARTIFACTS, flush=True)
