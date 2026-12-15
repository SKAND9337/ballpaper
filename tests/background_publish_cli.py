#!/usr/bin/env python3
"""Installed-package publisher discovery and cancellation, without elevation."""
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess as sp
import sys
import tempfile
import zlib

binary=Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(prefix='ballpaper-publish-cli-') as temp:
    root=Path(temp)
    env=dict(os.environ,XDG_CONFIG_HOME=str(root/'config'),XDG_STATE_HOME=str(root/'state'),XDG_CACHE_HOME=str(root/'cache'))
    helper=root/'helpers';helper.mkdir()
    fake=helper/'pkexec'
    fake.write_text('#!'+shutil.which('sh')+'\nprintf "%s\\n" "$@" > '+str(root/'arguments')+'\nexit 126\n')
    fake.chmod(0o700);env['PATH']=str(helper)+':'+env['PATH']
    def chunk(kind,data):return struct.pack('!I',len(data))+kind+data+struct.pack('!I',zlib.crc32(kind+data))
    image=root/'image.png'
    image.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('!IIBBBBB',2,2,8,2,0,0,0))+chunk(b'IDAT',zlib.compress(b'\0'+b'\xff\0\0'*2+b'\0'+b'\xff\0\0'*2))+chunk(b'IEND',b''))
    sp.run([str(binary),'backgrounds','enable','greeter'],env=env,check=True,stdout=sp.DEVNULL)
    result=sp.run([str(binary),'backgrounds','set','greeter',str(image)],env=env,text=True,capture_output=True)
    if Path('/').stat().st_uid != 0:
        # Nix's build user namespace maps host root to nobody. The production
        # ownership check must reject that environment, not weaken its trust
        # boundary to make an installed test pass. Run this script outside the
        # build sandbox as well to exercise the pkexec cancellation route.
        assert result.returncode!=0 and 'Install Ballpaper' in result.stderr,result.stderr
        assert not (root/'arguments').exists()
        print('Publisher rejected unmapped root ownership in build namespace')
        sys.exit(0)
    assert result.returncode!=0 and 'authorization was cancelled' in result.stderr,result.stderr
    args=(root/'arguments').read_text().splitlines()
    assert Path(args[0]).name=='ballpaper-greeter-publish' and args[1]=='--publish',args
    assert Path(args[0]).stat().st_uid==0, 'Publisher must be system-installed'
    assert Path(args[2]).is_file()
    print('Installed publisher discovery and cancelled authorization passed')
