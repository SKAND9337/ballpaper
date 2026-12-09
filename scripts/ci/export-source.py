#!/usr/bin/env python3
"""Archive the exact committed source once, with a reproducible snapshot identity."""
import argparse
import datetime
import gzip
import hashlib
import json
from pathlib import Path
import re
import subprocess as sp

def export(output):
    root=Path(sp.check_output(['git','rev-parse','--show-toplevel'],text=True).strip())
    if sp.check_output(['git','status','--porcelain','--untracked-files=normal'],cwd=root):
        raise ValueError('Commit the checkout before packaging; downloads must identify their exact source.')
    output=output.resolve()
    if output==root or root in output.parents or (output.exists() and any(output.iterdir())):
        raise ValueError('Use an empty output directory outside the checkout')
    output.mkdir(parents=True,exist_ok=True)
    commit=sp.check_output(['git','rev-parse','HEAD'],cwd=root,text=True).strip()
    epoch=int(sp.check_output(['git','show','-s','--format=%ct','HEAD'],cwd=root,text=True))
    version=re.search(r"version: '([0-9]+\.[0-9]+\.[0-9]+)'",(root/'meson.build').read_text())[1]
    archive=sp.check_output(['git','archive','--format=tar','--prefix=ballpaper-checkout/',commit],cwd=root)
    payload=gzip.compress(archive,mtime=0)
    (output/'source.tar.gz').write_bytes(payload)
    identity=dict(commit=commit,version=version,epoch=epoch,
                  timestamp=datetime.datetime.fromtimestamp(epoch,datetime.timezone.utc).strftime('%Y%m%d%H%M%S'),
                  sha256=hashlib.sha256(payload).hexdigest())
    (output/'source.json').write_text(json.dumps(identity,indent=2)+'\n')

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('output',type=Path)
    export(parser.parse_args().output)
