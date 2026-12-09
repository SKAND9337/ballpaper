#!/usr/bin/env bash
set -euo pipefail
target=${1:?usage: native.sh TARGET OUTPUT_DIRECTORY}
output=${2:?usage: native.sh TARGET OUTPUT_DIRECTORY}
cd "$(git rev-parse --show-toplevel)"
root=$PWD
mapfile -t selected < <(python3 - "$target" <<'PY'
import json, sys
targets=json.load(open('packaging/targets.json'))
row=next(t for t in targets if t['id']==sys.argv[1])
print(row['format']);print(row['image'])
PY
)
test "${#selected[@]}" = 2
format=${selected[0]}
image=${selected[1]}
if [[ -d "$output" && -n $(ls -A "$output") ]]; then
    echo 'Use an empty output directory.' >&2; exit 1
fi
python3 scripts/ci/export-source.py "$output/input"
output=$(realpath "$output")
docker run --rm --platform linux/amd64 \
    -v "$root:/source:ro" -v "$output/input:/input:ro" -v "$output:/output" \
    -e CI_JOBS="${CI_JOBS:-2}" -e PACKAGE_TARGET="$target" \
    "$image" bash /source/scripts/ci/native-build.sh "$format"
# A fresh container ensures build dependencies cannot hide broken runtime metadata.
docker run --rm --platform linux/amd64 \
    -v "$root:/source:ro" -v "$output/packages:/packages:ro" -v "$output:/output" \
    "$image" bash /source/scripts/ci/native-install.sh "$format"
python3 - "$output" "$target" "$image" <<'PY'
import hashlib,json,sys
from pathlib import Path
root=Path(sys.argv[1]);identity=json.loads((root/'input/source.json').read_text())
packages=[p for p in (root/'packages').iterdir() if p.name.endswith(('.deb','.rpm','.pkg.tar.zst'))]
if len(packages)!=1:raise ValueError('Expected exactly one application package')
package=packages[0]
result=dict(target=sys.argv[2],image=sys.argv[3],source=identity,package=package.name,
            sha256=hashlib.sha256(package.read_bytes()).hexdigest(),clean_install=True)
(root/'verified.json').write_text(json.dumps(result,indent=2)+'\n')
PY
