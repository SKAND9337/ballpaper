#!/usr/bin/env python3
"""Prepare a host-store-backed VM preview; do not launch or reconfigure the VM."""
import datetime
import json
from pathlib import Path
import shlex
import shutil
import struct
import subprocess
import sys
import zlib

package, destination = map(lambda value: Path(value).resolve(), sys.argv[1:3])
destination.mkdir(parents=True, exist_ok=True)
library = destination / 'library'
library.mkdir(exist_ok=True)
for executable in ('ballpaper', 'ballpaperd', 'ballpaperctl'):
    script = destination / ('run-' + executable)
    script.write_text('#!/bin/sh\nexec ' + shlex.quote(str(package / 'bin' / executable)) + ' "$@"\n')
    script.chmod(0o755)

def png(path, width, height, pixel):
    def chunk(kind, value):
        return struct.pack('!I', len(value)) + kind + value + struct.pack('!I', zlib.crc32(kind + value))
    rows = b''.join(b'\0' + bytes(v for x in range(width) for v in pixel(x, y)) for y in range(height))
    path.write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('!IIBBBBB', width, height, 8, 2, 0, 0, 0))
                     + chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b''))

for name, sky, land in [('01 Dawn.png', (231, 154, 104), (77, 73, 100)),
                        ('02 Blue hour.png', (102, 146, 195), (33, 59, 78)),
                        ('03 森 forest.png', (153, 185, 161), (36, 76, 63))]:
    def landscape(x, y, sky=sky, land=land):
        ridge = 250 + abs((x % 240) - 120) // 2
        if y > ridge:
            return land
        return tuple(int(c * (0.5 + 0.5 * y / 480)) for c in sky)
    png(library / name, 720, 480, landscape)
subprocess.run(['ffmpeg', '-nostdin', '-v', 'error', '-f', 'lavfi', '-i', 'testsrc2=size=640x360:rate=24',
                '-t', '6', '-c:v', 'libx264', '-pix_fmt', 'yuv420p', '-threads', '2', '-y',
                str(library / '04 Motion test.mp4')], check=True)
shutil.copyfile(Path(__file__).resolve().parent.parent / 'docs/VM_TESTING.md', destination / 'README.md')
(destination / 'build.json').write_text(json.dumps({'package': str(package),
    'prepared_utc': datetime.datetime.now(datetime.timezone.utc).isoformat(),
    'fixtures': 'Original synthetic graphics, generated for Ballpaper testing; no audio in video.'}, indent=2) + '\n')
print('Prepared:', destination)
print('In the guest: cd ~/Exchange/ballpaper-preview && ./run-ballpaper --layer --directory "$PWD/library"')
