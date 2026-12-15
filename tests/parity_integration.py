#!/usr/bin/env python3
"""Disposable two-display verification of library, history, locks and rules."""
import json
import os
import subprocess as sp
import time
from settings_io import write_data, read_data
from integration import ROOT, ARTIFACTS, RUNTIME, LIBRARY, BIN, png, start, stop, wait_for, processes, logs

env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
           XDG_STATE_HOME=str(ARTIFACTS/'state'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
           BALLPAPER_LIBRARY_ASSETS_DIR=str(ROOT/'vendor/noctalia-ui/assets'), BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'), WLR_BACKENDS='headless',
           WLR_HEADLESS_OUTPUTS='2', WLR_RENDERER='pixman', LIBGL_ALWAYS_SOFTWARE='1')
env['PULSE_SERVER'] = 'unix:' + str(RUNTIME / 'no-user-audio')
for key in ('WAYLAND_DISPLAY', 'DISPLAY', 'SWAYSOCK', 'NIRI_SOCKET', 'UMBRIEL_SOCKET', 'HYPRLAND_INSTANCE_SIGNATURE', 'DBUS_SESSION_BUS_ADDRESS'):
    env.pop(key, None)

def ctl(*args, okay=True):
    p = sp.run([str(BIN/'ballpaperctl'), *map(str,args)], env=env, capture_output=True, text=True)
    if okay:
        assert p.returncode == 0, p.stderr + p.stdout
        return json.loads(p.stdout)
    assert p.returncode != 0, p.stdout

def status(): return {row['name']:row for row in ctl('status')['outputs']}
def settled(output, path):
    row = status()[output]
    return row['pending'] is None and row['current'] and row['current']['path'] == str(path)
def apply(path, output='HEADLESS-1'):
    ctl('apply', path, '--output', output)
    wait_for(lambda:settled(output,path), 'Wallpaper did not settle')
def shot(name): sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
def keys(*args): sp.run(['wtype','-s','80',*args,'-s','100'],env=env,check=True)
def click(x,y):
    for line in (f'move {x} {y} 1280 800','click'):
        driver.stdin.write(line+'\n');driver.stdin.flush();assert driver.stdout.readline().strip()=='ok'
    time.sleep(.2)

try:
    a,b,c = [LIBRARY/(name+'.png') for name in ('a','b','c')]
    for path,colour in ((a,(220,30,20)),(b,(20,220,30)),(c,(20,30,220))):
        png(path,96,64,lambda x,y,c=colour:c)
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1280x800\noutput HEADLESS-2 mode 1280x800 position 1280 0\nseat seat0 fallback true\ndefault_border none\nfocus_follows_mouse no\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No compositor')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    daemon=start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'No daemon')
    ctl('history','clear','HEADLESS-1')
    apply(a);apply(b);apply(c)
    ctl('history','previous','HEADLESS-1');wait_for(lambda:settled('HEADLESS-1',b),'Previous did not apply')
    ctl('history','previous','HEADLESS-1');wait_for(lambda:settled('HEADLESS-1',a),'Second previous did not apply')
    ctl('history','next','HEADLESS-1');wait_for(lambda:settled('HEADLESS-1',b),'Forward did not apply')
    bad=LIBRARY/'broken.png';bad.write_bytes(b'broken')
    ctl('apply',bad,'--output','HEADLESS-1');wait_for(lambda:bool(status()['HEADLESS-1']['error']),'Bad image was not rejected')
    assert len(ctl('history','list','HEADLESS-1')['history']['HEADLESS-1']['entries'])==3
    bad.unlink()
    apply(b)
    ctl('library','favorite',a,'on');ctl('library','tags',a,'landscape','warm')
    ctl('library','hide',c,'on');assert len(ctl('library','list',LIBRARY))==2
    effects=ARTIFACTS/'effects.toml';write_data(effects,{'effects':[{'kind':'invert','amount':100}]})
    ctl('image','effects',a,effects)
    exported=ARTIFACTS/'exported.png';ctl('image','export',a,exported)
    assert exported.exists() and exported.read_bytes().startswith(b'\x89PNG')
    pixel=sp.run(['ffmpeg','-v','error','-i',str(exported),'-frames:v','1','-vf','scale=1:1','-f','rawvideo','-pix_fmt','rgb24','-threads','1','pipe:1'],env=env,capture_output=True,check=True).stdout
    assert all(abs(x-y)<=1 for x,y in zip(pixel,(35,225,235))), pixel
    ctl('image','export',a,exported,okay=False)
    write_data(effects,{});ctl('image','effects',a,effects)
    assert ctl('library','info',a)['width']==96
    ctl('buckets','directory',LIBRARY);ctl('buckets','create','Only red')
    f=ARTIFACTS/'filter.toml';write_data(f,{'favorites':True})
    ctl('buckets','filter','Only red',f);ctl('buckets','rotation','Only red','1','name')
    ctl('buckets','assign-output','Only red','HEADLESS-2')
    wait_for(lambda:settled('HEADLESS-2',a),'Smart display bucket did not rotate')
    ctl('lock','HEADLESS-2');apply(b,'HEADLESS-2');time.sleep(1.5)
    assert settled('HEADLESS-2',b) and status()['HEADLESS-2']['locked']
    ctl('rotation','next','HEADLESS-2');time.sleep(.5);assert settled('HEADLESS-2',b)
    stop(daemon);daemon=start([str(BIN/'ballpaperd')],env,'daemon-restored');time.sleep(.7)
    wait_for(lambda:settled('HEADLESS-2',b),'Locked wallpaper did not restore');assert status()['HEADLESS-2']['locked']
    ctl('unlock','HEADLESS-2');wait_for(lambda:settled('HEADLESS-2',a),'Unlocked display did not resume')
    rule={'id':'Always green','enabled':True,'path':str(b),'outputs':['HEADLESS-1'],'when':{'all':[{'output_count':[2,2]},{'time':['00:00','00:00']}]}}
    schedule=ARTIFACTS/'rules.toml';write_data(schedule,{'version':1,'enabled':True,'rules':[rule]})
    ctl('schedule','import',schedule);wait_for(lambda:status()['HEADLESS-1']['schedule_rule']=='Always green','Rule not detected')
    wait_for(lambda:settled('HEADLESS-1',b),'Conditional rule did not apply')
    assert settled('HEADLESS-2',a)
    ctl('lock','HEADLESS-1');apply(c);time.sleep(1.5);assert settled('HEADLESS-1',c)
    ctl('unlock','HEADLESS-1');wait_for(lambda:settled('HEADLESS-1',b),'Rule did not resume after unlock')
    ctl('schedule','disable');time.sleep(1.2);apply(a);time.sleep(1.2);assert settled('HEADLESS-1',a)
    # Hooks receive filenames as literal arguments, after a successful presentation.
    hook=ARTIFACTS/'hook.py';hook.write_text('import pathlib,sys\npathlib.Path(sys.argv[1]).write_text(sys.argv[2])\n')
    write_data(ARTIFACTS/'config/ballpaper/hooks.toml',{'version':1,'hooks':[{'event':'wallpaper','argv':['python3',str(hook),str(ARTIFACTS/'hook-result'),'{path}']}]})
    apply(c);wait_for(lambda:(ARTIFACTS/'hook-result').exists(),'Wallpaper hook did not run');assert (ARTIFACTS/'hook-result').read_text()==str(c)
    app=start([str(BIN/'ballpaper'),'--directory',str(LIBRARY)],env,'app');time.sleep(1)
    sp.run(['swaymsg','[app_id="ballpaper"] move to output HEADLESS-1'],env=env,check=True,stdout=sp.DEVNULL)
    driver=sp.Popen([str(BIN/'pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True);processes.append(driver);assert driver.stdout.readline().strip()=='ready'
    click(1000,96);shot('library-filters');keys('-k','Page_Down');shot('library-details')
    click(75,161);click(435,99);time.sleep(.4);shot('display-history')
    click(75,269);click(395,99);click(1195,99);shot('conditional-rule-editor')
    keys('-k','Page_Down');shot('conditional-rule-tree')
    sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    time.sleep(.3);shot('conditional-rule-compact')
    assert app.poll() is None
    sp.run(['swaymsg','[app_id="ballpaper"] resize set width 1280 px height 800 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    time.sleep(.3);click(1114,41);click(1153,388);shot('imported-rule-editor')
    click(400,99);keys('Edited from UI','-k','Return')
    click(680,374);keys('08:00','-k','Tab','18:00','-k','Return');click(1195,99)
    saved_rules=read_data(ARTIFACTS/'config/ballpaper/schedules.toml')
    assert saved_rules['rules'][0]['id']=='Edited from UI'
    assert saved_rules['rules'][0]['when']['all'][1]['time']==['08:00','18:00']
    assert not saved_rules['enabled']
    # Real video readiness and effective audio arbitration across two outputs.
    stop(app)
    video=LIBRARY/'audio.mp4'
    sp.run(['ffmpeg','-v','error','-f','lavfi','-i','color=c=blue:s=96x64:r=10',
            '-f','lavfi','-i','sine=frequency=440:sample_rate=44100','-t','2',
            '-c:v','mpeg4','-c:a','aac','-threads','1',str(video)],env=env,check=True)
    ctl('lock')
    apply(video,'HEADLESS-1');apply(video,'HEADLESS-2');ctl('unmute')
    wait_for(lambda:status()['HEADLESS-2']['playback'].get('duplicate_audio') is True,'Duplicate video audio was not suppressed')
    assert not status()['HEADLESS-1']['playback']['muted']
    ctl('mute','HEADLESS-1')
    wait_for(lambda:status()['HEADLESS-2']['playback'].get('muted') is False,'Audio did not transfer to the other display')
    ctl('playback-policy','set','deduplicate_audio','off');ctl('unmute','HEADLESS-1')
    wait_for(lambda:all(row['playback'].get('muted') is False for row in status().values()),'Disabling duplicate arbitration did not unmute both displays')
    print(json.dumps({'result':'passed','artifacts':str(ARTIFACTS)}),flush=True)
finally:
    for p in reversed(processes): stop(p)
    for log in logs: log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
