#!/usr/bin/env python3
"""Exercise Library sources and the complete YouTube download/apply UI offline."""
import json
import os
import subprocess as sp
import time
from settings_io import read_data
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, png, start, stop, wait_for, processes, logs

env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
         XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='pixman',
         LIBGL_ALWAYS_SOFTWARE='1',BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),
         PULSE_SERVER='unix:'+str(RUNTIME/'no-audio'),HTTPS_PROXY='http://127.0.0.1:1',https_proxy='http://127.0.0.1:1')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','UMBRIEL_SOCKET','DBUS_SESSION_BUS_ADDRESS'):env.pop(key,None)
def keys(*args):sp.run(['wtype','-s','80',*args,'-s','100'],env=env,check=True)
def click(x,y):
    for command in (f'move {x} {y} 1280 800','click'):
        pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
    time.sleep(.15)
def source(index):
    click((350,420,525,620)[index], 36)
def shot(name):sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
def calls():return [json.loads(line) for line in (ARTIFACTS/'calls.jsonl').read_text().splitlines()] if (ARTIFACTS/'calls.jsonl').exists() else []
def ctl(*args):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,args)],env=env))
try:
    png(LIBRARY/'green.png',120,80,lambda x,y:(30,190,70))
    clip=ARTIFACTS/'fixture.mkv';sp.run(['ffmpeg','-v','error','-f','lavfi','-i','testsrc2=size=160x100:rate=10','-t','1','-c:v','ffv1','-threads','1',str(clip)],env=env,check=True)
    helpers=ARTIFACTS/'bin';helpers.mkdir();helper=helpers/'yt-dlp'
    helper.write_text('''#!/usr/bin/env python3
import json,os,pathlib,shutil,sys,time
args=sys.argv[1:]
root=pathlib.Path(os.environ['BALLPAPER_SOURCE_TEST'])
with (root/'calls.jsonl').open('a') as f:f.write(json.dumps(args)+'\\n')
if '--dump-single-json' in args:
    if 'slow' in args[-1]:time.sleep(8)
    if 'fail' in args[-1]:print('Fixture service unavailable',file=sys.stderr);sys.exit(1)
    print(json.dumps({'entries':[{'id':'abcdefghijk','title':'Forest video fixture','channel':'Test artist','duration':1}]}))
else:
    shutil.copyfile(root/'fixture.mkv',args[args.index('-o')+1].replace('%(ext)s','mkv'))
''');helper.chmod(0o755)
    env['PATH']=str(helpers)+os.pathsep+env['PATH'];env['BALLPAPER_SOURCE_TEST']=str(ARTIFACTS)
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1280x800\nseat seat0 fallback true\ndefault_border none\nfocus_follows_mouse no\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No compositor')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    daemon=start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'No daemon')
    app=start([str(BIN/'ballpaper'),'--directory',str(LIBRARY)],env,'app');time.sleep(1)
    pointer=sp.Popen([str(BIN/'pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True);processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
    shot('local-library');click(334,755);time.sleep(.3);shot('direct-image-editor');click(80,126)
    # Online sources are opt-in: a disabled tab stays on Local until its source is saved as on.
    saved=ARTIFACTS/'config/ballpaper/online-sources.toml'
    def sources(*rows,on):
        click(75,447)
        for row in rows:click(1148 if on else 1208,(503,545,587)[row])
        shot('online-sources');click(1181,759);time.sleep(.3)
    assert not saved.exists()
    source(3);shot('sources-off');keys('-M','ctrl','f','-m','ctrl','green','-k','Return');time.sleep(.5)
    assert not calls(),'A disabled YouTube tab opened'
    sources(2,on=True)
    wait_for(lambda:saved.exists(),'Online sources did not save')
    assert read_data(saved)==dict(version=1,wallhaven=False,bing=False,youtube=True)
    click(75,125);shot('youtube-on')
    source(3);shot('youtube-empty');keys('forest','-k','Return')
    wait_for(lambda:len(calls())==1,'Typing on YouTube source did not search');time.sleep(.8);shot('youtube-results')
    click(1111,755)
    target=LIBRARY/'YouTube/abcdefghijk.mkv';wait_for(lambda:target.exists(),'Download action did not save video')
    wait_for(lambda:ctl('status')['outputs'][0]['current'] and ctl('status')['outputs'][0]['current']['path']==str(target) and not ctl('status')['outputs'][0]['pending'],'Downloaded video did not play')
    assert ctl('status')['outputs'][0]['video']['backend']=='ffmpeg'
    assert len(calls())==2 and '--dump-single-json' not in calls()[1]
    assert calls()[1][calls()[1].index('-f')+1]=='bestvideo[height<=1080]+bestaudio/best[height<=1080]'
    wait_for(lambda:ctl('status')['outputs'][0]['video']['completed_loops']>=2,'Downloaded video did not loop')
    # Set & lock rotation is available on the YouTube page after download and locks
    # automatic replacements without downloading a second copy.
    click(850,704)
    wait_for(lambda:ctl('status')['outputs'][0]['locked'],'Set & lock rotation did not lock automatic changes')
    assert len(calls())==2
    ctl('unlock')
    shot('youtube-applied')
    click(1000,96);keys('fail','-k','Return');wait_for(lambda:len(calls())==3,'Retry search did not execute');time.sleep(.5);shot('youtube-error')
    click(1000,96);keys('slow','-k','Return');wait_for(lambda:len(calls())==4,'Slow search did not start');shot('youtube-searching')
    click(1195,96);shot('youtube-cancelled')
    # Turning off the open source returns the Library to Local.
    sources(2,on=False);click(75,125);time.sleep(.3);shot('youtube-off')
    keys('-M','ctrl','f','-m','ctrl','green','-k','Return');time.sleep(.5)
    assert len(calls())==4,'YouTube stayed open after it was turned off'
    sources(0,1,2,on=True)
    wait_for(lambda:read_data(saved)==dict(version=1,wallhaven=True,bing=True,youtube=True),'Online sources did not all turn on')
    click(75,125)
    source(2);time.sleep(.5);shot('bing-source')
    source(1);time.sleep(.5);shot('wallhaven-source')
    source(0);time.sleep(.5);shot('returned-local')
    click(75,160);click(435,99);time.sleep(.5)
    for command in ('move 410 332 1280 800','down','move 740 332 1280 800','up'):
        pointer.stdin.write(command+'\n');pointer.stdin.flush()
        assert pointer.stdout.readline().strip()=='ok'
        time.sleep(.12)
    wait_for(lambda:ctl('status')['outputs'][0]['current']['volume']==75,
             'Dragging display volume did not apply its final value')
    assert app.poll() is None
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS))),flush=True)
finally:
    for p in reversed(processes):stop(p)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
