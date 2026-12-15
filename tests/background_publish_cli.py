#!/usr/bin/env python3
"""Installed-package manual publication commands, without elevation."""
import json
import os
from pathlib import Path
import shutil
import shlex
import struct
import subprocess as sp
import sys
import tempfile
import zlib

binary=Path(sys.argv[1]).resolve()
if (Path('/var/lib/ballpaper')/('user-'+str(os.getuid()))).exists():
    sys.exit('Refusing to exercise the system publication path after live greeter setup; use isolated unit tests.')
with tempfile.TemporaryDirectory(prefix='ballpaper-publish-cli-') as temp:
    root=Path(temp)
    env=dict(os.environ,XDG_CONFIG_HOME=str(root/'config'),XDG_STATE_HOME=str(root/"state ' $ (image)"),XDG_CACHE_HOME=str(root/'cache'))
    helper=root/'helpers';helper.mkdir()
    for name in ('sudo','pkexec'):
        fake=helper/name
        fake.write_text('#!'+shutil.which('sh')+'\nprintf "%s\\n" "$@" > '+shlex.quote(str(root/'arguments'))+'\nexit 0\n')
        fake.chmod(0o700)
    env['PATH']=str(helper)+':'+env['PATH']
    def chunk(kind,data):return struct.pack('!I',len(data))+kind+data+struct.pack('!I',zlib.crc32(kind+data))
    image=root/'image.png'
    image.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('!IIBBBBB',2,2,8,2,0,0,0))+chunk(b'IDAT',zlib.compress(b'\0'+b'\xff\0\0'*2+b'\0'+b'\xff\0\0'*2))+chunk(b'IEND',b''))
    sp.run([str(binary),'backgrounds','select','greeter','regreet'],env=env,check=True,stdout=sp.DEVNULL)
    sp.run([str(binary),'backgrounds','enable','greeter'],env=env,check=True,stdout=sp.DEVNULL)
    result=sp.run([str(binary),'backgrounds','set','greeter',str(image)],env=env,text=True,capture_output=True)
    if Path('/').stat().st_uid != 0:
        # Nix's build user namespace maps host root to nobody. The production
        # ownership check must reject that environment, not weaken its trust
        # boundary to make an installed test pass. Run this script outside the
        # build sandbox as well to exercise the generated command.
        assert result.returncode!=0 and 'Install Ballpaper' in result.stderr,result.stderr
        assert not (root/'arguments').exists()
        print('Publisher rejected unmapped root ownership in build namespace')
        sys.exit(0)
    assert result.returncode==0,result.stderr
    prepared=json.loads(result.stdout)
    assert prepared['ok'] and prepared['published'] is False
    assert not (root/'arguments').exists(), 'Preparation launched authentication'
    args=shlex.split(prepared['command'])
    assert args[:2]==['sudo','--'] and Path(args[2]).name=='ballpaper-greeter-publish' and args[3:]==['--setup'],args
    assert Path(args[2]).stat().st_uid==0, 'Publisher must be system-installed'
    assert Path(prepared['exported_image']).is_file()
    assert prepared['published_image'].endswith('/user-'+str(os.getuid())+'/greeter.png')
    # Permissions are a one-time operation, independent of the selected image.
    image.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('!IIBBBBB',2,2,8,2,0,0,0))+chunk(b'IDAT',zlib.compress(b'\0'+b'\0\xff\0'*2+b'\0'+b'\0\xff\0'*2))+chunk(b'IEND',b''))
    second=json.loads(sp.check_output([str(binary),'backgrounds','set','greeter',str(image)],env=env))
    assert second['command']==prepared['command']
    assert not (root/'arguments').exists(), 'Preparation launched authentication'
    # Only explicitly executing the copied command invokes our fake sudo.
    # Real shells must preserve every argument, including the unusual state path.
    sp.run([shutil.which('sh'),'-c',prepared['command']],env=env,check=True)
    assert (root/'arguments').read_text().splitlines()==args[1:]
    # Execute the actual copied Noctalia instructions against a mock consumer,
    # then verify a later wallpaper selection refreshes its path automatically.
    calls=root/'noctalia.jsonl';fake=helper/'noctalia'
    fake.write_text('#!'+sys.executable+'\nimport json,sys\nwith open('+repr(str(calls))+',"a") as f: f.write(json.dumps(sys.argv[1:])+"\\n")\n')
    fake.chmod(0o700);env['PATH']=str(helper)+':'+str(binary.parent)+':'+os.environ['PATH']
    sp.run([str(binary),'backgrounds','select','lockscreen','noctalia'],env=env,check=True,stdout=sp.DEVNULL)
    guide=sp.check_output([str(binary),'backgrounds','setup','noctalia'],env=env,text=True)
    sp.run([shutil.which('sh'),'-c',guide],env=env,check=True,stdout=sp.DEVNULL)
    sp.run([str(binary),'backgrounds','enable','lockscreen'],env=env,check=True,stdout=sp.DEVNULL)
    sp.run([str(binary),'backgrounds','set','lockscreen',str(image)],env=env,check=True,stdout=sp.DEVNULL)
    calls=[json.loads(line) for line in calls.read_text().splitlines()]
    assert calls[0][:3]==['msg','config-set','lockscreen.wallpaper']
    assert json.loads(calls[0][3])==str(Path(env['XDG_STATE_HOME'])/'ballpaper/backgrounds/lockscreen.png')
    assert calls[1]==['msg','config-set','lockscreen.blurred_desktop','false']
    assert calls[2][:3]==['msg','config-set','lockscreen.wallpaper'] and Path(json.loads(calls[2][3])).is_file()
    assert json.loads(calls[2][3])!=json.loads(calls[0][3]), 'Repeated lock updates must use a fresh cache key'
    print('One-time setup, explicit consumers, copied Noctalia instructions and later automatic refresh passed')
