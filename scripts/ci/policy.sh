#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
actionlint
shellcheck scripts/ci/*.sh
gitleaks git --redact --no-banner
gitleaks dir --redact --no-banner .github
gitleaks dir --redact --no-banner scripts/ci
