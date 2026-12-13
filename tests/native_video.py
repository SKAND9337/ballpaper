#!/usr/bin/env python3
"""Native playback, shared decoding, pause, colour and real audio on private servers."""
import array
import json
import math
import select
import os
import re
from pathlib import Path
import subprocess as sp
import time
import sys
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, png, start, stop, wait_for, processes, logs

env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
           XDG_STATE_HOME=str(ARTIFACTS/'state'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
           WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='2', WLR_RENDERER='pixman',
           LIBGL_ALWAYS_SOFTWARE='1', BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),
           PULSE_SERVER='unix:'+str(RUNTIME/'pulse-test'))
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','DBUS_SESSION_BUS_ADDRESS','NIRI_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','UMBRIEL_SOCKET'):
    env.pop(key,None)
if '--gpu' in sys.argv:
    env['WLR_RENDERER']='gles2'
    for key in ('LIBGL_ALWAYS_SOFTWARE','__EGL_VENDOR_LIBRARY_FILENAMES','LIBGL_DRIVERS_PATH'):env.pop(key,None)
def ctl(*args):
    return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,args)],env=env))
def status(): return {row['name']:row for row in ctl('status')['outputs']}
def apply(path,output):
    ctl('apply',path,'--output',output)
    wait_for(lambda:status()[output]['current'] and status()[output]['current']['path']==str(path) and not status()[output]['pending'], 'Video did not settle')
def pixels(output):
    raw=sp.check_output(['grim','-o',output,'-t','ppm','-'],env=env)
    _,size,_,pixels=raw.split(b'\n',3);w,h=map(int,size.split());i=((h//2)*w+w//2)*3
    return tuple(pixels[i:i+3])
def cpu():
    fields=Path(f'/proc/{daemon.pid}/stat').read_text().split()
    return (int(fields[13])+int(fields[14]))/os.sysconf('SC_CLK_TCK')
def measure():
    before=cpu();t=time.monotonic();time.sleep(2)
    return dict(cpu_percent=round((cpu()-before)/(time.monotonic()-t)*100,2),rss_mib=round(int(Path(f'/proc/{daemon.pid}/statm').read_text().split()[1])*os.sysconf('SC_PAGE_SIZE')/1048576,2))
def rms():
    record=sp.Popen(['parec','--device=wallpaper-test.monitor','--format=float32le','--rate=48000','--channels=2','--raw'],env=env,stdout=sp.PIPE,stderr=sp.DEVNULL)
    try:
        data=bytearray();needed=48000*2*4//2;deadline=time.monotonic()+5
        while len(data)<needed:
            timeout=deadline-time.monotonic()
            if timeout<=0 or not select.select([record.stdout],[],[],timeout)[0]:raise RuntimeError('Audio monitor timed out')
            chunk=os.read(record.stdout.fileno(),needed-len(data))
            if not chunk:raise RuntimeError('Audio monitor closed')
            data.extend(chunk)
        samples=array.array('f');samples.frombytes(data);return math.sqrt(sum(x*x for x in samples)/len(samples))
    finally: record.terminate();record.wait(timeout=5)
try:
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1920x1080\noutput HEADLESS-2 mode 1920x1080 position 1920 0\nseat seat0 fallback true\ndefault_border none\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No compositor')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    start(['pulseaudio','--daemonize=no','--exit-idle-time=-1','--use-pid-file=no','--disable-shm=yes','-n',
           '--load=module-native-protocol-unix socket='+str(RUNTIME/'pulse-test')+' auth-anonymous=1',
           '--load=module-null-sink sink_name=wallpaper-test rate=48000'],env,'pulse')
    wait_for(lambda:(RUNTIME/'pulse-test').exists(),'Private audio server did not start')
    still=LIBRARY/'still.png';png(still,96,64,lambda x,y:(0,0,255))
    motion=LIBRARY/'motion.mkv'
    sp.run(['ffmpeg','-v','error','-f','lavfi','-i','testsrc2=size=1920x1080:rate=30',
            '-f','lavfi','-i','sine=frequency=440:sample_rate=48000','-t','1.5','-c:v','libx264','-preset','ultrafast','-crf','20',
            '-c:a','pcm_s16le','-threads','1',str(motion)],env=env,check=True)
    daemon=start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'No daemon')
    apply(still,'HEADLESS-2');apply(motion,'HEADLESS-1')
    one=measure();first=status()['HEADLESS-1']['video']
    assert first['backend']=='ffmpeg' and first['consumers']==1
    assert first['decoded_frames']>45, 'Clip did not loop'
    alias=LIBRARY/'alias.mkv';alias.symlink_to(motion)
    apply(alias,'HEADLESS-2');two=measure();rows=status()
    assert rows['HEADLESS-1']['video']['stream_id']==rows['HEADLESS-2']['video']['stream_id'], 'Same file decoded twice'
    assert rows['HEADLESS-1']['video']['consumers']==2
    assert rows['HEADLESS-1']['video']['frame_bytes']==1920*1080*3//2
    assert not Path(f'/proc/{daemon.pid}/task/{daemon.pid}/children').read_text().strip(), 'Playback spawned a helper'
    ctl('pause','HEADLESS-1');time.sleep(.25);frozen=pixels('HEADLESS-1');other=pixels('HEADLESS-2')
    wait_for(lambda:pixels('HEADLESS-2')!=other,'Other display stopped with paused display')
    assert pixels('HEADLESS-1')==frozen,'Independent pause lost its frozen frame'
    ctl('pause','HEADLESS-2');time.sleep(.25);count=status()['HEADLESS-1']['video']['decoded_frames'];paused=measure()
    assert status()['HEADLESS-1']['video']['decoded_frames']==count, 'All-paused source kept decoding'
    ctl('resume');wait_for(lambda:status()['HEADLESS-1']['video']['decoded_frames']>count,'Source failed to resume')
    # Alias identity is canonical for decoding; use identical paths for existing audio policy.
    apply(motion,'HEADLESS-2');ctl('unmute');ctl('volume','100');time.sleep(.4)
    loud=rms();assert loud>.03, ('Missing native audio',loud,status())
    ctl('volume','25');time.sleep(.3);quiet=rms();assert loud*.1<quiet<loud*.45, ('Volume did not affect samples',loud,quiet)
    ctl('mute');time.sleep(.2);silent=rms();assert silent<.001, ('Mute left audible samples',silent)
    ctl('unmute','HEADLESS-2');time.sleep(.3);assert rms()>.005, 'Other display could not own audio'
    ctl('pause');time.sleep(.2);assert rms()<.001,'Paused source remained audible'
    # Limited-range YUV conversion must preserve saturated colours.
    red=LIBRARY/'red.mp4'
    sp.run(['ffmpeg','-v','error','-f','lavfi','-i','color=c=red:s=320x180:r=10','-t','1','-c:v','mpeg4','-threads','1',str(red)],env=env,check=True)
    apply(red,'HEADLESS-1');wait_for(lambda:pixels('HEADLESS-1')[0]>245 and max(pixels('HEADLESS-1')[1:])<6,'YUV colour conversion incorrect')
    for suffix in ('gif','apng','vp9.mkv','av1.mkv'):
        animation=LIBRARY/('animation.'+suffix)
        codec = ['-c:v','libvpx-vp9','-deadline','realtime'] if suffix=='vp9.mkv' else ['-c:v','libaom-av1','-cpu-used','8'] if suffix=='av1.mkv' else []
        sp.run(['ffmpeg','-v','error','-f','lavfi','-i','testsrc2=size=160x100:rate=10',
                '-t','1',*codec,'-threads','1',str(animation)],env=env,check=True)
        apply(animation,'HEADLESS-1');ctl('resume','HEADLESS-1')
        before=pixels('HEADLESS-1');wait_for(lambda:pixels('HEADLESS-1')!=before,suffix+' did not animate')
        wait_for(lambda:status()['HEADLESS-1']['video']['completed_loops']>=2,suffix+' did not loop twice')
    apply(still,'HEADLESS-1');apply(still,'HEADLESS-2')
    wait_for(lambda:not sp.check_output(['pactl','list','short','sink-inputs'],env=env).strip(),'Audio stream outlived wallpaper')
    result=dict(result='passed',artifacts=str(ARTIFACTS),one_display=one,two_displays=two,all_paused=paused,decoder=first['decoder'],audio_rms=dict(loud=loud,quiet=quiet,muted=silent))
    match=re.search(r'renderer="([^"]+)"',(ARTIFACTS/'daemon.log').read_text())
    result['renderer']=match.group(1) if match else 'unknown'
    (ARTIFACTS/'result.json').write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps(result,indent=2),flush=True)
finally:
    for p in reversed(processes):stop(p)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
