#!/usr/bin/env python3
"""Picker Styles: choosing a style, the tabbed editor, resets and unsaved changes."""
import json,os,subprocess as sp,time
from settings_io import read_data,write_data
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,png,start,start_keyboard,stop,wait_for,processes,logs

W,H=1100,800
env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),XDG_STATE_HOME=str(ARTIFACTS/'state'),
         XDG_CACHE_HOME=str(ARTIFACTS/'cache'),XDG_DATA_HOME=str(ARTIFACTS/'data'),WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='pixman',
         LIBGL_ALWAYS_SOFTWARE='1',BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'))
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','DBUS_SESSION_BUS_ADDRESS'):env.pop(key,None)
prefs=ARTIFACTS/'config/ballpaper';prefs.mkdir(parents=True)
config=prefs/'layer.toml'
def saved():return read_data(config)
def layout(name):return saved()['layouts'][name]
def library_view():return read_data(prefs/'picker.toml')['view']
def bucket_style():return read_data(prefs/'buckets.toml')['buckets']['all'].get('picker_view','default')
def keys(*args):sp.run(['wtype','-s','80',*args,'-s','100'],env=env,check=True);time.sleep(.15)
def save():keys('-M','ctrl','s','-m','ctrl')
def shot(name):sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
def frame():return sp.check_output(['grim','-t','ppm','-o','HEADLESS-1','-'],env=env).split(b'\n',3)[3]
def colour(x,y,data=None):return tuple((data or frame())[(y*W+x)*3:(y*W+x)*3+3])
def preview():
    # Only the live preview, so nothing else on the page counts as movement.
    data=frame();return b''.join(data[(y*W+240)*3:(y*W+590)*3] for y in range(190,370))
def asking():
    # The red Don't Save button proves the warning was drawn, not just that its clicks are handled.
    red,green,blue=colour(603,430)
    return red>green+30 and green>90 and blue>90
try:
    for i in range(6):png(LIBRARY/f'{i}.png',96,64,lambda x,y,i=i:((i*30+x)%256,(y*3)%256,140))
    conf=ARTIFACTS/'sway.conf';conf.write_text(f'output HEADLESS-1 mode {W}x{H}\nseat seat0 fallback true\nfocus_follows_mouse no\nfor_window [app_id="ballpaper"] border none\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No compositor')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')));start_keyboard(env)
    write_data(prefs/'layer.toml',{'version':1,'view':'slices'})
    sp.run([str(BIN/'ballpaperctl'),'buckets','picker','all','collection'],env=env,check=True,stdout=sp.DEVNULL)
    app=start([str(BIN/'ballpaper'),'--settings','--directory',str(LIBRARY)],env,'app');time.sleep(1)
    pointer=sp.Popen([str(BIN/'pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True);processes.append(pointer)
    assert pointer.stdout.readline().strip()=='ready'
    def send(*commands):
        for command in commands:
            pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok';time.sleep(.06)
        time.sleep(.2)
    def click(x,y):send(f'move {x} {y} {W} {H}','click')
    cancel,discard,keep=(lambda:click(492,443)),(lambda:click(603,443)),(lambda:click(714,443))
    back=lambda:click(934,41)

    # A style picked in the fullscreen picker belongs to its bucket. Use still replaces it, everywhere.
    assert read_data(prefs/'buckets.toml')['buckets']['all']['picker_view']=='collection'
    shot('library');click(288,311)                       # Slices is the saved default, but not what appears.
    wait_for(lambda:bucket_style()=='default','The bucket kept its old style')
    assert library_view()=='slices','Use did not change the Library'
    # Use switches style without opening it; Customise opens the editor without switching.
    click(578,311)
    wait_for(lambda:saved()['view']=='depth','Use did not save the style');original=saved();shot('library-depth')
    click(414,311);save();assert (saved()['view'],library_view())==('slices','slices'),'Customise or Save & use failed'
    back();click(578,311);wait_for(lambda:saved()['view']=='depth','Back did not return to the library')
    assert saved()['layouts']==original['layouts'],'Choosing a style changed its settings'

    # Dragging the preview edits the draft only. Back asks first, and Cancel keeps the edit.
    click(705,311);shot('editor')
    send(f'move 400 250 {W} {H}','down',f'move 400 240 {W} {H}','up');shot('dragged')
    assert saved()==original,'Dragging saved without asking'
    back();shot('asking');assert asking(),'Back lost the changes without asking'
    cancel();assert not asking()
    keys('-k','Escape');assert asking(),'Escape lost the changes without asking'
    keep();wait_for(lambda:layout('depth')['height_percent']<60,'Save in the warning did not save')
    tall=layout('depth')['height_percent']

    # A second edit can be thrown away, from the keyboard shortcut for another style too.
    keys('-k','2','-k','Right');keys('-k','3');assert asking(),'Switching style lost the changes'
    discard();assert not asking() and layout('depth')['height_percent']==tall
    save();assert saved()['view']=='wall','Switching style did not continue after Don\'t Save'
    assert layout('depth')['height_percent']==tall,'Discarded changes were saved with another style'

    # Save in the warning keeps the edit without switching style. Only Use and Save & use switch.
    keys('-k','4','-k','Left');back();assert asking();keep()
    wait_for(lambda:layout('hex')['height_percent']!=original['layouts']['hex']['height_percent'],'Save in the warning lost the edit')
    assert (saved()['view'],library_view())==('wall','wall'),'Save in the warning switched style'

    # A style chosen for this bucket while the editor is open is the one in use. Saving its settings
    # must not make it the default for every other bucket.
    sp.run([str(BIN/'ballpaperctl'),'buckets','picker','all','hand'],env=env,check=True,stdout=sp.DEVNULL)
    keys('-k','6','-k','Left');save()
    assert layout('hand')['height_percent']!=original['layouts']['hand']['height_percent'],'Hand was not saved'
    assert (saved()['view'],bucket_style(),library_view())==('wall','hand','wall'),'Saving a style replaced the default'
    keys('-k','3');save();assert (saved()['view'],bucket_style())==('wall','default'),'Save & use left the bucket on its old style'

    # One setting's reset leaves the others alone.
    keys('-k','2','-k','Down','-k','Right');save();assert layout('depth')['position_percent']==55
    click(970,233);save()                                # The arrow beside Picker height.
    assert (layout('depth')['height_percent'],layout('depth')['position_percent'])==(100,55),layout('depth')
    # Revert returns to the saved settings, so nothing is left to warn about.
    keys('-k','2','-k','Left');back();assert asking(),'Nothing to revert';cancel();shot('changed');click(365,759);back();assert not asking(),'Revert left unsaved changes'

    # Settings that only exist after another choice can be reset too.
    keys('-k','2','-k','Down','-k','Down','-k','Right','-k','Down','-k','Right');save()
    assert layout('depth')['independent_card_size'] and layout('depth')['card_width_percent']==53,layout('depth')
    shot('card-width');click(973,543);save();assert layout('depth')['card_width_percent']==52,'Card width did not reset'
    # Reset removes rows. Arrow keys must stay on the open tab instead of reaching a hidden one.
    keys('-k','2',*['-k','Down']*8,'-k','Right','-k','Right','-k','Down');click(248,759)
    keys('-k','Right');save();assert layout('depth')['border_width']==0,'An arrow key changed a hidden tab'
    assert not layout('depth')['independent_card_size'] and not layout('depth')['separate_preview'],'Reset failed'

    # Keyboard navigation follows the tabs, and the animation plays in the editor.
    keys('-k','2',*['-k','Down']*8);shot('appearance')
    keys('-k','Right');save();assert layout('depth')['corner_radius']==28,'Arrow keys did not reach Appearance'
    # Capturing the desktop requires a deliberate saved choice, shared by all styles.
    assert saved().get('desktop_frost',False) is False,'Existing configuration opted into capture'
    keys('-k','Down','-k','Down','-k','Down','-k','Right');shot('frost-opt-in')
    assert saved()['desktop_frost'] is False,'Editing the capture choice saved it immediately'
    save();assert saved()['desktop_frost'] is True,'Frost opt-in was not reachable in Appearance'
    keys('-k','3');save();assert saved()['desktop_frost'] is True,'Changing styles lost the global opt-in'
    keys('-k','2',*['-k','Down']*11,'-k','Left');save()
    assert saved()['desktop_frost'] is False,'Could not turn desktop capture off'
    click(1010,149);time.sleep(.8)
    before=preview();time.sleep(.5);assert preview()!=before,'Animation did not play';shot('animation')
    # Afterwards it stays finished while the page redraws, until Space plays it again.
    time.sleep(4);finished=preview()
    for y in range(120,400,40):send(f'move 100 {y} {W} {H}');assert preview()==finished,'The finished animation flashed'
    keys('-k','space');time.sleep(.4);assert preview()!=finished,'Space did not replay the animation'
    # The window's close button asks too.
    keys('-k','Down','-k','Right');click(1050,41);assert asking() and app.poll() is None,'Closing lost the changes'
    discard();wait_for(lambda:app.poll() is not None,'App did not close')
    assert layout('depth')['departure_duration_ms']==2200

    # Settings that can't be read are never replaced with defaults.
    broken=saved();broken['layouts']['depth']['gap']=500;write_data(config,broken);before=config.read_bytes()
    app=start([str(BIN/'ballpaper'),'--settings','--directory',str(LIBRARY)],env,'broken');time.sleep(1)
    click(288,311);shot('unreadable');assert config.read_bytes()==before,'Use replaced unreadable settings'
    keys('-k','2','-k','Left');save();assert config.read_bytes()==before,'Save replaced unreadable settings'
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS))),flush=True)
except Exception:
    shot('failure');raise
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
