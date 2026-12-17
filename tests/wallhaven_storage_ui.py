#!/usr/bin/env python3
"""Rotate an offline Wallhaven pool, then keep images through native UI controls."""
import json, os, subprocess as sp, time
from settings_io import read_data, write_data
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, png, start, start_keyboard, stop, wait_for, processes, logs

env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
           XDG_STATE_HOME=str(ARTIFACTS/'state'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
           WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='1', WLR_RENDERER='pixman',
           LIBGL_ALWAYS_SOFTWARE='1', BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),
           HTTPS_PROXY='http://127.0.0.1:1', https_proxy='http://127.0.0.1:1',
           DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','DBUS_SESSION_BUS_ADDRESS'):
    env.pop(key, None)
prefs = ARTIFACTS/'config/ballpaper'; prefs.mkdir(parents=True)
folder = ARTIFACTS/'my wallpapers'; folder.mkdir()
chosen = ARTIFACTS/'chosen downloads'; chosen.mkdir()
cache = ARTIFACTS/'cache/ballpaper/wallhaven-media'; cache.mkdir(parents=True)
source = dict(kind='search', label='Offline nature', filters=dict(q='nature'), limit=24)
identity = {k:v for k,v in source.items() if k != 'label'}
source_id = 14695981039346656037
for byte in json.dumps(identity, sort_keys=True, separators=(',', ':')).encode():
    source_id = ((source_id ^ byte) * 1099511628211) & ((1 << 64)-1)
paths = [cache/'wallhaven-abc123.png', cache/'wallhaven-abc124.png']
for path, colour in zip(paths, [(35,180,85), (65,95,220)]):
    png(path, 160, 100, lambda x,y,c=colour:c)
    item_id = path.stem.removeprefix('wallhaven-')
    write_data(path.with_suffix('.png.source.json'), dict(provider='Wallhaven', cache=True,
        download=f'https://w.wallhaven.cc/full/ab/{path.name}', page=f'https://wallhaven.cc/w/{item_id}',
        wallpaper=dict(id=item_id, provider='Wallhaven')))
manifest = ARTIFACTS/f'state/ballpaper/wallhaven/{source_id}.json'
manifest.parent.mkdir(parents=True)
write_data(manifest, dict(items=[dict(path=str(p)) for p in paths], updated=int(time.time()),
                          next_sync=int(time.time())+3600, error='', progress=2))
write_data(prefs/'buckets.toml', dict(version=1, active_bucket='nature', directory=str(LIBRARY), workspaces={}, buckets={
    'all':dict(name='All wallpapers', members=[], interval_seconds=0, order='shuffle'),
    'nature':dict(name='Nature', members=[], folders=[str(folder)], wallhaven=[source],
                  interval_seconds=1, rotation_enabled=True, order='name')}))
write_data(prefs/'online-sources.toml',dict(wallhaven=True))

def ctl(*args): return json.loads(sp.check_output([str(BIN/'ballpaperctl'), *map(str,args)], env=env))
def current(): return (ctl('status')['outputs'][0].get('current') or {}).get('path')
def keys(*args): sp.run(['wtype','-s','80',*args,'-s','100'], env=env, check=True)
def shot(name): sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/(name+'.png'))], env=env, check=True)
try:
    portal = sp.Popen([str(BIN/'file-chooser-test'),'--serve',str(chosen)], env=env,
                      stdin=sp.PIPE, stdout=sp.PIPE, text=True, start_new_session=True)
    processes.append(portal); env['DBUS_SESSION_BUS_ADDRESS']=portal.stdout.readline().strip()
    assert env['DBUS_SESSION_BUS_ADDRESS'].startswith('unix:')
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1280x900\nseat seat0 fallback true\nfocus_follows_mouse no\ndefault_border none\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No compositor')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    start_keyboard(env)
    start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'No daemon')
    first=wait_for(lambda:current(),'Cached source did not supply rotation')
    second=wait_for(lambda:current() if current()!=first else None,'Cached pool did not rotate')
    assert {first,second}==set(map(str,paths))
    assert not list(folder.iterdir()) and not (LIBRARY/'Wallhaven').exists()
    ctl('lock');ctl('apply',paths[0])
    wait_for(lambda:current()==str(paths[0]),'Fixture wallpaper not applied')
    app=start([str(BIN/'ballpaper'),'--windowed','--directory',str(LIBRARY)],env,'app');time.sleep(1)
    pointer=sp.Popen([str(BIN/'pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
    def click(x,y):
        for command in (f'move {x} {y} 1280 900','click'):
            pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
        time.sleep(.25)
    click(75,160);click(435,99);time.sleep(.4);shot('cached-wallpaper-controls')
    click(850,332)
    kept=folder/paths[0].name
    wait_for(lambda:kept.exists(),'Favourite did not save directly into the bucket folder')
    wait_for(lambda:read_data(prefs/'library.toml')['items'][str(kept)]['favorite'],'Favourite was not recorded on the kept copy')
    assert kept.read_bytes()==paths[0].read_bytes() and not (folder/'Wallhaven').exists()
    # A folder picker sets both a global default and an explicit bucket override.
    click(75,125);keys('w');click(1050,145);click(400,402)
    wait_for(lambda:read_data(prefs/'wallhaven.toml').get('download_directory')==str(chosen),'Default download folder did not save')
    shot('download-destination')
    click(500,556)
    wait_for(lambda:read_data(prefs/'buckets.toml')['buckets']['nature'].get('download_directory')==str(chosen),'Bucket download folder did not save')
    ctl('apply',paths[1]);wait_for(lambda:current()==str(paths[1]),'Second wallpaper not applied')
    click(75,160);click(435,99);time.sleep(.4);click(400,332)
    wait_for(lambda:(chosen/paths[1].name).exists(),'Download ignored the explicit bucket folder')
    assert not (folder/paths[1].name).exists() and all(p.exists() for p in paths)
    shot('download-kept')
    ctl('apply',kept);wait_for(lambda:current()==str(kept),'Kept wallpaper not applied')
    click(75,160);click(390,285) # Additional Settings for the kept image.
    def annotation():return read_data(prefs/'library.toml')['items'][str(kept)]
    click(1230,160);wait_for(lambda:annotation().get('favorite') is False,'Details heart did not remove the favourite')
    click(1230,160);wait_for(lambda:annotation().get('favorite') is True,'Details heart did not restore the favourite')
    click(300,412);keys('Forest, River','-k','Return')
    click(300,523);keys('Kept offline','-M','shift','-k','Return','-m','shift','Second line')
    click(1110,40) # Back saves the note and returns to Current Displays.
    wait_for(lambda:annotation().get('notes')=='Kept offline\nSecond line','Back did not save the note for the kept Wallhaven file')
    assert annotation()['tags']==['forest','river'] and annotation()['favorite']
    click(390,285);click(300,523)
    clipboard='Pasted first line\nPasted second line'
    selection=sp.Popen(['wl-copy','--foreground'],stdin=sp.PIPE,text=True,env=env,start_new_session=True)
    processes.append(selection)
    with selection.stdin as pipe:pipe.write(clipboard)
    wait_for(lambda:sp.run(['wl-paste','--no-newline','--type','text'],env=env,
                          capture_output=True,text=True).stdout==clipboard,
             'Clipboard owner did not publish the multiline note')
    keys('-M','ctrl','v','-m','ctrl');time.sleep(.3)
    click(1110,40)
    wait_for(lambda:annotation().get('notes')==clipboard,'Pasting notes collapsed the line break')
    shot('kept-wallpaper-annotations')
    assert app.poll() is None
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS),checks=['offline cache rotation','no automatic library downloads','favourite keeps copy in bucket folder','global and bucket folder choosers','explicit download destination','saved Wallhaven tags and notes'])),flush=True)
except Exception:
    if 'WAYLAND_DISPLAY' in env:shot('failure')
    raise
finally:
    for proc in reversed(processes):stop(proc)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
