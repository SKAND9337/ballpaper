#!/usr/bin/env python3
"""Verification-only use of Noctalia. Ballpaper generation never invokes it.
Pass --reference build/theme-reference to refresh pinned goldens after reviewing
UPSTREAM.json. Installed Noctalia verifies decoder parity and exported palettes.
"""
import argparse,json,os,subprocess as sp,tempfile,struct,zlib
from pathlib import Path
ROOT=Path(__file__).resolve().parent.parent
parser=argparse.ArgumentParser();parser.add_argument('--reference',type=Path);args=parser.parse_args()
fixtures=ROOT/'tests/fixtures/themes';binary=Path(os.environ.get('BALLPAPER_TEST_BIN',ROOT/'build/parity'))/'ballpaperctl'
with tempfile.TemporaryDirectory(prefix='ballpaper-upstream-') as tmp:
    root=Path(tmp);env=dict(os.environ,XDG_CONFIG_HOME=str(root/'config'),XDG_STATE_HOME=str(root/'state'),XDG_CACHE_HOME=str(root/'cache'),XDG_CONFIG_DIRS=str(root/'system'),HOME=str(root))
    for key in ('NOCTALIA_CONFIG_HOME','NOCTALIA_STATE_HOME','WAYLAND_DISPLAY','DISPLAY','SWAYSOCK'):env.pop(key,None)
    def ctl(*cmd):
        out=sp.check_output([str(binary),*map(str,cmd)],env=env);return json.loads(out) if out.strip() else None
    schemes=ctl('colors','schemes')
    if args.reference:
        def chunk(kind,value):return struct.pack('!I',len(value))+kind+value+struct.pack('!I',zlib.crc32(kind+value))
        w,h=211,87;rows=b''.join(b'\0'+bytes(v for x in range(w) for v in ((x*3+y)%256,(x+y*5)%256,(x*7+y*11)%256,(x*13+y*3)%256)) for y in range(h))
        (fixtures/'alpha.png').write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('!IIBBBBB',w,h,8,6,0,0,0))+chunk(b'IDAT',zlib.compress(rows))+chunk(b'IEND',b''))
        for name,options in [('source.jpg',['-q:v','2']),('alpha.webp',['-lossless','1'])]:
            sp.run(['ffmpeg','-v','error','-y','-i',str(fixtures/('alpha.png' if name.endswith('webp') else 'source.png')),*options,str(fixtures/name)],env=env,check=True)
        # TIFF orientation 6 (90 degrees clockwise), independent of JPEG encoding.
        data=(fixtures/'source.jpg').read_bytes();exif=b'Exif\0\0II'+struct.pack('<HIH',42,8,1)+struct.pack('<HHIHHI',0x112,3,1,6,0,0)
        (fixtures/'oriented.jpg').write_bytes(data[:2]+b'\xff\xe1'+struct.pack('!H',len(exif)+2)+exif+data[2:])
        golden={name:{s:json.loads(sp.check_output([str(args.reference.resolve()),str(fixtures/name),s],env=env)) for s in schemes} for name in ('source.png','alpha.png','source.jpg','oriented.jpg','alpha.webp')}
        (fixtures/'preprocessing.json').write_text(json.dumps(golden,indent=2)+'\n')
    golden=json.loads((fixtures/'preprocessing.json').read_text())
    count=0
    for name,expected in golden.items():
        for scheme,roles in expected.items():
            ctl('colors','generate',fixtures/name,scheme);palette=ctl('colors','show')
            actual={mode:{role:value[mode]['color'] for role,value in palette['colors'].items()} for mode in ('dark','light')}
            assert actual==roles,(name,scheme)
            count+=1
    # The installed shell has a different core revision. M3 seed/surface tokens
    # are unchanged there: compare these to verify its independent codec path.
    for name in golden:
        upstream=json.loads(sp.check_output(['noctalia','theme',str(fixtures/name),'--scheme','m3-tonal-spot','--both'],env=env))
        for mode in ('dark','light'):
            for role in ('source_color','primary','on_primary','surface','on_surface'):
                assert upstream[mode][role]==golden[name]['m3-tonal-spot'][mode][role],(name,role,'installed decoder mismatch')
    ctl('colors','builtin',ctl('colors','builtins')[0]);ctl('colors','set','primary','#AbCdEf');ctl('palettes','bind',fixtures/'source.png');ctl('colors','export-noctalia',root/'bundle')
    exported=next((root/'bundle/config/palettes').glob('*.json'))
    upstream=json.loads(sp.check_output(['noctalia','theme','--theme-json',str(exported),'--both'],env=env))
    assert upstream['dark']['primary']=='#abcdef'
    ours=ctl('colors','show')
    for mode in ('dark','light'):
        for role,value in ours['colors'].items():
            if role.startswith('terminal_'):assert upstream[mode][role].lower()==value[mode]['color'].lower(),role
    print(f'Passed {count} pinned full-palette comparisons, 5 installed-Noctalia decoder checks, fixed-role/terminal export compatibility.')
