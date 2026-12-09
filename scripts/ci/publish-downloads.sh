#!/usr/bin/env bash
# Runs only after every check succeeds on trusted main; serialized by the workflow.
set -euo pipefail
assets=$(realpath "${1:?usage: publish-downloads.sh ASSETS COMMIT}")
commit=${2:?}
: "${GH_REPO:?Set GH_REPO}"
[[ "$commit" =~ ^[0-9a-f]{40}$ ]]
(cd "$assets" && sha256sum --check SHA256SUMS)
mapfile -t files < <(python3 - "$assets/source.json" "$commit" <<'PY'
import json,sys
assert json.load(open(sys.argv[1]))['commit']==sys.argv[2]
for row in json.load(open('packaging/targets.json')):print(row['asset'])
print('ballpaper-source.tar.gz\nsource.json\nSHA256SUMS')
PY
)
test "${#files[@]}" = 8
for file in "${files[@]}"; do test -s "$assets/$file"; done
test -s "$assets/release-notes.md"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
if gh api "repos/$GH_REPO/releases/tags/development" > "$work/release.json" 2> "$work/error"; then
    python3 - "$work/release.json" <<'PY'
import json,sys
assert not json.load(open(sys.argv[1])).get('immutable',False), 'Rolling downloads need a mutable prerelease'
PY
    relationship=$(gh api "repos/$GH_REPO/compare/development...$commit" --jq '.status')
    case "$relationship" in
        ahead|identical) ;;
        behind) echo 'A newer development build is already published; keeping it.'; exit 0 ;;
        *) echo "Refusing divergent development history: $relationship" >&2; exit 1 ;;
    esac
    # The checksum manifest is uploaded last so partial updates are detectable.
    for file in "${files[@]}"; do gh release upload development "$assets/$file" --clobber; done
    gh api --method PATCH "repos/$GH_REPO/git/refs/tags/development" -f sha="$commit" -F force=true > /dev/null
    gh release edit development --title 'Latest development build' --prerelease --latest=false --notes-file "$assets/release-notes.md"
elif grep -Fq '(HTTP 404)' "$work/error"; then
    paths=();for file in "${files[@]}"; do paths+=("$assets/$file"); done
    gh release create development "${paths[@]}" --target "$commit" --title 'Latest development build' \
        --prerelease --latest=false --notes-file "$assets/release-notes.md"
    gh api --method PATCH "repos/$GH_REPO/git/refs/tags/development" -f sha="$commit" -F force=true > /dev/null
else
    cat "$work/error" >&2;exit 1
fi
