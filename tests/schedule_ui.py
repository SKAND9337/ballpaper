#!/usr/bin/env python3
"""Schedule owns swap effects and fixed/random durations, including compact editing."""
from settings_io import read_data, write_data
import json,os,subprocess as sp,time
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,png,start,stop,wait_for,processes,logs

env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='pixman',BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','DBUS_SESSION_BUS_ADDRESS'):env.pop(key,None)
prefs=ARTIFACTS/'config/ballpaper'
def bucket():return read_data(prefs/'buckets.toml')['buckets']['all']
def effect():return read_data(prefs/'transitions.toml')
def keys(*args):
    sp.run(['wtype','-s','60',*args,'-s','100'],env=env,check=True);time.sleep(.2)
def shot(name):sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
try:
    png(LIBRARY/'a.png',120,80,lambda x,y:(35,95,210))
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1024x768\nseat seat0 fallback true\nfocus_follows_mouse no\nfor_window [app_id="ballpaper"] border none\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No compositor')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    daemon=start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'No service')
    app=start([str(BIN/'ballpaper'),'--windowed','--directory',str(LIBRARY)],env,'app');time.sleep(.8)
    pointer=sp.Popen([str(BIN/'pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True);processes.append(pointer)
    assert pointer.stdout.readline().strip()=='ready'
    def click(x,y):
        for command in (f'move {x} {y} 1024 768','click'):
            pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
        time.sleep(.15)
    click(75,269);time.sleep(1);shot('schedule-initial')
    click(500,603);keys('-k','Home','-k','Down','-k','Down','-k','Down','-k','Return')
    wait_for(lambda:effect()['effect']=='wipe','Schedule effect did not save')
    click(580,646);assert effect()['duration_ms']==2500,effect()
    click(900,603);keys('-k','End','-k','Return');assert effect()['direction']=='down'
    def timer():return bucket()['interval_seconds'],bucket()['interval_max_seconds'],bucket()['rotation_enabled']
    MODE,MINUS,HOURS,PLUS=[(x,249) for x in (490,596,680,960)]
    SHORTEST,LONGEST=(610,249),(820,249)
    ON,OFF=(892,201),(952,201)
    def duration(point,hours,minutes,seconds,save=True):
        click(*point);keys(str(hours),'-k','Tab',str(minutes),'-k','Tab',str(seconds))
        if save:keys('-k','KP_Enter')
    # Each component is editable; setting a time does not switch the timer on.
    duration(HOURS,1,2,3)
    assert timer()==(3723,3723,False),timer()
    shot('every-hours-minutes-seconds')
    # Tab navigation permits a temporary zero while replacing the entire duration.
    duration(HOURS,0,0,80,False);shot('seconds-draft');keys('-k','KP_Enter')
    wait_for(lambda:bucket()['interval_seconds']==80,'Seconds did not save');assert not bucket()['rotation_enabled']
    # Reverse navigation edits minutes from seconds, then hours from minutes.
    click(890,249);keys('-M','shift','-k','Tab','-m','shift','2','-k','ISO_Left_Tab','1','-k','Return')
    assert timer()[:2]==(3740,3740),timer()
    duration(HOURS,0,1,20)
    click(*PLUS);assert timer()[:2]==(81,81)
    click(*MINUS);click(*MINUS);assert timer()[:2]==(79,79);shot('every-79')
    click(*ON);assert timer()==(79,79,True)
    # Choosing the other mode swaps the controls beside it and leaves the timer running.
    click(*MODE);shot('timer-modes');keys('-k','Home','-k','Return');assert timer()==(39,118,True),timer()
    duration(SHORTEST,0,15,0,False);keys('-k','Tab','2','-k','Tab','0','-k','Tab','0','-k','Return');shot('random-range')
    wait_for(lambda:timer()==(900,7200,True),'Random range did not save')
    # Each mode gets its own times back.
    click(*MODE);keys('-k','End','-k','Return');assert timer()==(79,79,True),timer()
    click(*MODE);keys('-k','Home','-k','Return');assert timer()==(900,7200,True),timer()
    # Bucket Added Order is last, and unavailable without chosen wallpapers.
    click(400,317);shot('shuffle-styles');keys('-k','End','-k','Return');assert bucket()['order']=='oldest',bucket()
    click(*OFF);assert timer()==(900,7200,False)
    click(*ON);assert timer()==(900,7200,True);shot('schedule-saved')
    # Invalid input keeps the saved timer, and Escape cancels it.
    before=bucket();duration(LONGEST,0,0,0)
    assert bucket()==before,'Invalid range replaced saved timing'
    shot('invalid-range');keys('-k','Escape')
    duration(LONGEST,8760,0,1)
    assert bucket()==before,'Duration above one year replaced saved timing'
    keys('-k','Escape')
    click(*LONGEST);keys('-k','BackSpace','-k','Return')
    assert bucket()==before,'Empty component replaced saved timing'
    keys('-k','Escape')
    sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    time.sleep(.3);shot('schedule-compact')
    # Leaving the page saves a finished value that was not confirmed with Enter.
    click(500,295);keys('3');shot('random-range-compact-inline');click(75,197)
    wait_for(lambda:bucket()['interval_max_seconds']==10800,'Leaving the page dropped the typed time')
    click(75,269)
    keys('-k','Page_Down');shot('schedule-compact-scrolled')
    click(75,197);shot('buckets-without-library-folder')
    click(75,128);shot('library-without-swap-controls')
    assert effect()['effect']=='wipe' and effect()['duration_ms']==2500 and effect()['direction']=='down'
    assert app.poll() is None,'Schedule editor crashed'
    # Closing from the compositor also keeps a typed time.
    click(75,269);duration((500,295),2,30,0,False);sp.run(['swaymsg','[app_id="ballpaper"] kill'],env=env,check=True,stdout=sp.DEVNULL)
    wait_for(lambda:app.poll() is not None,'Window did not close')
    assert timer()==(900,9000,True),'Closing dropped the typed time'
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS))),flush=True)
except Exception:
    shot('failure');raise
finally:
    for p in reversed(processes):stop(p)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
