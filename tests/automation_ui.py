#!/usr/bin/env python3
"""Automation tabs, live status, the guided rule editor, and unsaved App Settings changes."""
import json,os,subprocess as sp,time
from settings_io import read_data,write_data
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,png,start,stop,wait_for,processes,logs

W,H=1100,900
env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),XDG_STATE_HOME=str(ARTIFACTS/'state'),
         XDG_CACHE_HOME=str(ARTIFACTS/'cache'),XDG_DATA_HOME=str(ARTIFACTS/'data'),WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='2',WLR_RENDERER='pixman',
         BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','DBUS_SESSION_BUS_ADDRESS'):env.pop(key,None)
prefs=ARTIFACTS/'config/ballpaper';prefs.mkdir(parents=True)
appearance=prefs/'appearance.toml'
def rules():return read_data(prefs/'schedules.toml')['rules']
def opacity():return read_data(appearance)['background_opacity'] if appearance.exists() else 75
def ctl(*args):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,args)],env=env))
def status():return {row['name']:row for row in ctl('status')['outputs']}
def keys(*args):sp.run(['wtype','-s','60',*args,'-s','100'],env=env,check=True);time.sleep(.2)
def shot(name):sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
def dialog(name,x):
    # The red button proves the dialog was drawn, not just that its clicks are handled.
    shot(name);data=sp.check_output(['grim','-t','ppm','-o','HEADLESS-1','-'],env=env).split(b'\n',3)[3]
    red,green,blue=data[(486*W+x)*3:(486*W+x)*3+3]
    assert red>green+30 and green>90 and blue>90,f'{name} was not drawn: {(red,green,blue)}'
def swaymsg(*args):sp.run(['swaymsg',*args],env=env,check=True,stdout=sp.DEVNULL)
try:
    png(LIBRARY/'a.png',120,80,lambda x,y:(35,95,210));png(LIBRARY/'b.png',120,80,lambda x,y:(180,60,40))
    write_data(prefs/'schedules.toml',{'version':1,'enabled':True,'rules':[
        {'id':'Second screen','enabled':True,'bucket':'all','interval_seconds':3600,'outputs':['HEADLESS-2'],'when':{'time':['00:00','00:00']}}]})
    conf=ARTIFACTS/'sway.conf';conf.write_text(f'output HEADLESS-1 mode {W}x{H} pos 0 0\noutput HEADLESS-2 mode 800x600 pos 4000 0\nseat seat0 fallback true\nfocus_follows_mouse no\nfor_window [app_id="ballpaper"] border none\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No compositor')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')));swaymsg('focus output HEADLESS-1')
    ctl('buckets','directory',LIBRARY);ctl('buckets','rotation','all',1800,'name')
    start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'No service')
    wait_for(lambda:status()['HEADLESS-2'].get('schedule_rule')=='Second screen','Saved rule did not apply')
    def launch(*args):
        app=start([str(BIN/'ballpaper'),'--directory',str(LIBRARY),*args],env,'app');time.sleep(1);return app
    app=launch()
    pointer=sp.Popen([str(BIN/'pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True);processes.append(pointer)
    assert pointer.stdout.readline().strip()=='ready'
    def send(*commands):
        for command in commands:
            pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
        time.sleep(.25)
    def click(x,y):send(f'move {x} {y} {W} {H}','click')

    def choose(x):click(x,486);time.sleep(.2)             # A dialog button.
    # One button pauses and resumes every display, following the service's own state.
    click(75,269);time.sleep(1);shot('rotation')
    click(880,388);wait_for(lambda:all(row['rotation_paused'] for row in status().values()),'Pause all failed')
    time.sleep(.5);shot('paused')
    click(880,388);wait_for(lambda:not any(row['rotation_paused'] for row in status().values()),'Resume all failed')

    # Build a rule without typing list syntax.
    click(395,99);time.sleep(.5);shot('rules')
    click(1015,99)                                        # New rule
    click(400,99);keys('Work week','-k','Return')
    click(690,306);keys('08:30','-k','Tab','18:15','-k','Return') # Tab moves from start to end
    click(300,362);keys('-k','Down','-k','Return')        # Add condition: Days
    for x in (550,616):click(x,374)                       # Remove Monday and Tuesday.
    click(470,374);keys('-k','End','-k','Return')         # The new row is "is not".
    shot('rule-built')
    click(1015,99)
    built=wait_for(lambda:next((r for r in rules() if r['id']=='Work week'),None),'Rule was not saved')
    assert built['when']=={'all':[{'time':['08:30','18:15']},{'not':{'weekdays':[3,4,5]}}]},built
    assert built['interval_seconds']==1800 and built['outputs']==[] and built['bucket']=='all',built
    shot('rules-saved')

    # Reorder, switch off, and edit the older single-condition rule from its card.
    click(866,514);assert [r['id'] for r in rules()]==['Work week','Second screen']
    click(1034,331);assert not rules()[0]['enabled']
    click(979,514);shot('rule-migrated')
    click(560,306);keys('-k','End','-k','Return')         # Start at sunset.
    shot('rule-sunset')
    click(690,306);keys('-k','minus','45','-k','Return')
    click(1015,99);wait_for(lambda:rules()[1]['when']=={'all':[{'time':['sunset-45','00:00']}]},'Solar offset did not save')
    # Solar words in names remain plain text, including when confirming an unchanged field.
    for name in ('sunrise','sunset rule','Second screen'):
        click(979,514);click(400,99);keys(name,'-k','Return');click(1015,99)
        assert rules()[1]['id']==name,'Solar-prefixed rule could not be renamed'
        click(979,514);click(400,99);keys('-k','Return');click(1015,99)
        assert rules()[1]['id']==name,'Rule name was displayed as a solar offset'
    # Names stay unique, and a failed save keeps the editor open.
    click(979,514);click(400,99);keys('Work week','-k','Return');click(1015,99)
    assert rules()[1]['id']=='Second screen';shot('duplicate-name')
    # Leaving an edited rule asks first. A duplicate name cannot be saved, so Save stays here.
    click(930,41);dialog('rule-unsaved',552);choose(690);shot('rule-save-failed')
    assert rules()[1]['id']=='Second screen'
    click(400,99);keys('Evenings','-k','Return')
    click(75,269);choose(500);click(75,269);choose(590)    # Cancel, then Don't Save, from the active page.
    assert rules()[1]['id']=='Second screen'
    click(395,99);click(979,514);click(400,99);keys('Evenings') # A typed name counts before Enter.
    keys('-k','F3');choose(690);wait_for(lambda:rules()[1]['id']=='Evenings','Rule was not saved before leaving')
    shot('rule-saved-then-settings')
    # An untouched rule leaves at once, and time fields stay open while their total is zero.
    click(75,269);click(395,99);click(1015,99);click(930,41);shot('untouched-rule')
    click(979,514);HOURS=(527,547)
    click(*HOURS);keys('0','-k','Tab','20','-k','Tab','5','-k','KP_Enter');shot('rule-twenty-minutes')
    click(1015,99);wait_for(lambda:rules()[1]['interval_seconds']==1205,'Repeat time was lost while passing zero')
    # Deleting asks first, and Enter never confirms it.
    click(1040,514);dialog('delete-rule',674);keys('-k','Return');assert len(rules())==2
    keys('-k','Escape');assert len(rules())==2
    click(1040,514);choose(690);wait_for(lambda:len(rules())==1,'Rule was not deleted')

    # App Settings: cancel stays, Don't Save restores, Save persists and then continues.
    def settings():click(75,447)
    settings();click(1026,152);keys('40','-k','Return')
    click(75,125);dialog('unsaved-dialog',552)
    click(75,161)                                         # The page behind ignores clicks.
    choose(500);click(1026,152);keys('45','-k','Return');shot('cancelled')
    click(75,125);choose(590);time.sleep(.3);shot('discarded');assert opacity()==75
    settings();shot('settings-restored')
    click(1026,152);keys('40')                            # A typed value counts before Enter.
    click(75,125);choose(690);wait_for(lambda:opacity()==40,'Save did not persist')
    shot('saved-then-library')
    settings();click(1026,152);keys('45','-M','ctrl','s','-m','ctrl') # Save while still typing.
    wait_for(lambda:opacity()==45,'Ctrl+S did not save a typed percentage')
    click(1026,152);keys('55','-k','Return','-k','Escape');keys('-k','Escape')
    assert app.poll() is None;keys('-k','Escape');keys('-k','Return')
    wait_for(lambda:opacity()==55,'Enter did not save from the dialog')
    # Moving to the other slider commits typed percentages; invalid input stays editable.
    settings();click(1026,152);keys('40');click(700,200);click(1000,840)
    assert opacity()==40,'Frosting slider discarded typed opacity'
    click(1026,196);keys('35');click(700,156);click(1000,840)
    assert read_data(appearance)['frosting']==35,'Opacity slider discarded typed frosting'
    before=read_data(appearance)
    click(1026,152);keys('101');click(700,200);click(1000,840)
    assert read_data(appearance)==before,'Another slider discarded an invalid percentage'
    keys('-M','ctrl','a','-m','ctrl','55');click(700,200);click(1000,840)
    assert opacity()==55,'Invalid percentage did not remain editable'
    # Closing from the app or compositor asks first, and the window keeps working.
    settings();click(1026,152);keys('65','-k','Return');click(1051,41);time.sleep(.3)
    assert app.poll() is None,'Close button dropped unsaved changes'
    choose(500);swaymsg('[app_id="ballpaper"] kill');time.sleep(.5)
    assert app.poll() is None,'Compositor close dropped unsaved changes'
    dialog('close-dialog',552);choose(590)
    wait_for(lambda:app.poll() is not None,'Window did not close after Don\'t Save');assert opacity()==55
    app=launch('--appearance');swaymsg('[app_id="ballpaper"] kill')
    wait_for(lambda:app.poll() is not None,'Clean window did not close')
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS))),flush=True)
except Exception:
    shot('failure');raise
finally:
    for p in reversed(processes):stop(p)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
