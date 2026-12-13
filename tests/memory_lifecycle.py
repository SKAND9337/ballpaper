#!/usr/bin/env python3
"""Measure large-image browsing and picker teardown on a private compositor."""
import json, os, shutil, subprocess as sp, time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, ROOT, start, stop, wait_for, processes, logs
from settings_io import write_data

env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
           XDG_STATE_HOME=str(ARTIFACTS/'state'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
           BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'), WLR_BACKENDS='headless',
           WLR_HEADLESS_OUTPUTS='1', WLR_RENDERER='pixman', LIBGL_ALWAYS_SOFTWARE='1')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','DBUS_SESSION_BUS_ADDRESS','NIRI_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','UMBRIEL_SOCKET'):
    env.pop(key, None)
def keys(*args): sp.run(['wtype','-s','60',*args,'-s','100'],env=env,check=True)
def ctl(*args): return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,args)],env=env))
def private_mib(proc):
    assert proc.poll() is None, f'Process exited during measurement: {proc.returncode}'
    return sum(int(line.split()[1]) for line in open(f'/proc/{proc.pid}/smaps_rollup') if line.startswith(('Private_Clean:', 'Private_Dirty:')))//1024
def click(x,y):
    for cmd in (f'move {x} {y} 1280 900','click'):
        pointer.stdin.write(cmd+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
    time.sleep(.5)
try:
    source=ARTIFACTS/'large.png'
    sp.run(['ffmpeg','-v','error','-f','lavfi','-i','testsrc2=size=3840x2160','-frames:v','1','-threads','1',str(source)],env=env,check=True)
    for i in range(40): shutil.copyfile(source,LIBRARY/f'{i:02d}.png')
    config=ARTIFACTS/'config/ballpaper';config.mkdir(parents=True)
    write_data(config/'picker.toml',dict(version=1,view='wall'))
    write_data(config/'layer.toml',dict(version=1,view='wall',directory=str(LIBRARY)))
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1280x900\nseat seat0 fallback true\ndefault_border none\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No compositor')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    daemon=start([str(BIN/'ballpaperd')],env,'daemon')
    wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'No daemon')
    daemon_samples=[]
    for i in range(8):
        path=LIBRARY/f'{i:02d}.png';ctl('apply',path)
        wait_for(lambda:ctl('status')['outputs'][0]['current'] and ctl('status')['outputs'][0]['current']['path']==str(path) and not ctl('status')['outputs'][0]['pending'],'Wallpaper did not settle')
        time.sleep(1.3);daemon_samples.append(private_mib(daemon))
    app=start([str(BIN/'ballpaper'),'--directory',str(LIBRARY)],env,'app');time.sleep(3)
    helper=BIN/'pointer-test-driver'
    if not helper.exists(): helper=ROOT/'build/pointer-test-driver'
    pointer=sp.Popen([str(helper),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True);processes.append(pointer)
    assert pointer.stdout.readline().strip()=='ready'
    samples=[]
    for cycle in range(3):
        click(80,125) # Library
        keys(*sum((['-k','Right'] for _ in range(16)),[]));time.sleep(2)
        visible=private_mib(app)
        click(80,860) # About: no gallery or effect previews
        time.sleep(1);samples.append(dict(visible=visible,hidden=private_mib(app)))
    stop(app)
    print(json.dumps(dict(daemon_mib=daemon_samples,app_mib=samples)),flush=True)
    layers=[]
    def frame(): return sp.check_output(['grim','-o','HEADLESS-1','-t','ppm','-'],env=env)
    frame();time.sleep(1.3)
    daemon_before_layers=private_mib(daemon)
    for i in range(3):
        desktop=frame()
        layer=start([str(BIN/'ballpaper'),'--layer','--view','wall','--directory',str(LIBRARY)],env,f'layer-{i}')
        wait_for(lambda:frame()!=desktop,'Layer did not become visible',timeout=60)
        time.sleep(1.3);layers.append(private_mib(layer));keys('-k','Escape')
        wait_for(lambda:layer.poll() is not None,'Layer picker did not exit')
    result=dict(metric='private MiB (USS)',daemon_mib=daemon_samples,app_mib=samples,layer_mib=layers,daemon_before_layers_mib=daemon_before_layers,daemon_after_layers_mib=private_mib(daemon))
    (ARTIFACTS/'memory.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result,indent=2),flush=True)
    if not os.environ.get('BALLPAPER_MEMORY_BASELINE'):
        assert max(daemon_samples[2:])-daemon_samples[0]<64, 'Repeated decodes retained more than 64 MiB'
    assert samples[-1]['hidden']<=samples[0]['hidden']+32, 'Repeated visits retained more than 32 MiB'
    assert private_mib(daemon)<=daemon_before_layers+16, 'Closed layer pickers increased daemon memory'
finally:
    for proc in reversed(processes): stop(proc)
    for log in logs: log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
