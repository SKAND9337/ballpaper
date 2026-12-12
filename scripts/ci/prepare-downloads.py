#!/usr/bin/env python3
"""Publishable assets must come from all five tested packages of one source commit."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil

ROOT=Path(__file__).resolve().parents[2]
def digest(path):return hashlib.sha256(path.read_bytes()).hexdigest()
def prepare(artifacts,output,commit,repository,run_id):
    if not re.fullmatch('[0-9a-f]{40}',commit):raise ValueError('Expected a full source commit')
    if not re.fullmatch(r'[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+',repository) or not run_id.isdigit():raise ValueError('Invalid repository/run ID')
    if output.exists() and any(output.iterdir()):raise ValueError('Output must be empty')
    targets=json.loads((ROOT/'packaging/targets.json').read_text())
    identity=None;assets={};source=None
    for target in targets:
        root=artifacts/f"native-{target['id']}-{commit}"
        verified=json.loads((root/'verified.json').read_text())
        current=json.loads((root/'input/source.json').read_text())
        if verified['target']!=target['id'] or verified['image']!=target['image'] or verified['clean_install'] is not True:
            raise ValueError('Package target or clean-install result mismatch')
        if current['commit']!=commit or verified['source']!=current or (identity and identity!=current):
            raise ValueError('Package sources differ')
        identity=current
        name=verified['package']
        if not re.fullmatch(r'ballpaper[-_][A-Za-z0-9.+~_-]+\.(deb|rpm|pkg\.tar\.zst)',name):raise ValueError('Invalid package filename')
        package=root/'packages'/name
        source=root/'input/source.tar.gz'
        if package.is_symlink() or source.is_symlink() or digest(package)!=verified['sha256'] or digest(source)!=identity['sha256']:
            raise ValueError('Package/source checksum mismatch')
        smoke=json.loads((root/'smoke/result.json').read_text())
        if smoke.get('result')!='passed':raise ValueError('Installed Wayland smoke test did not pass')
        assets[target['asset']]=package
    output.mkdir(parents=True,exist_ok=True)
    for name,path in assets.items():shutil.copyfile(path,output/name)
    shutil.copyfile(source,output/'ballpaper-source.tar.gz')
    (output/'source.json').write_text(json.dumps(identity,indent=2)+'\n')
    (output/'SHA256SUMS').write_text(''.join(f'{digest(path)}  {path.name}\n' for path in sorted(output.iterdir())))
    notes=(f'Built from [{commit[:12]}](https://github.com/{repository}/commit/{commit}). '
           f'[Build and checks](https://github.com/{repository}/actions/runs/{run_id}).\n\n'
           'Unsigned x86_64 development snapshots. Choose your exact distribution. '
           'These direct downloads require no GitHub login. Verify SHA256SUMS and keep source.json to record the revision.\n\n')
    for target in targets:notes+=f"### {target['name']}\n\nDownload `{target['asset']}`, then:\n\n```sh\n{target['install']}\n```\n\n"
    notes+='Requires a Wayland session with layer-shell support. Video playback is native; YouTube downloads need yt-dlp and FFmpeg tools, palette generation is bundled, with Hellwal available as an optional backend.\n'
    (output/'release-notes.md').write_text(notes)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('artifacts',type=Path);p.add_argument('output',type=Path)
    p.add_argument('--commit',required=True);p.add_argument('--repository',required=True);p.add_argument('--run-id',required=True)
    a=p.parse_args();prepare(a.artifacts,a.output,a.commit,a.repository,a.run_id)
