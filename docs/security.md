# Security and privacy

## Reporting vulnerabilities

Use GitHub's [private vulnerability reporting](https://github.com/weegulus/ballpaper/security/advisories/new)
for suspected security problems. Include the affected commit, reproduction steps,
impact and a minimal sample where useful. Do not post credentials or private
wallpaper files. The [repository security policy](../SECURITY.md) defines support.

## Local application boundaries

Ballpaper runs as your desktop user. It is not a sandbox for hostile media.
Images are decoded by native libraries; videos run through mpvpaper/libmpv and
FFmpeg. Helpers inherit your user's access. Keep Ballpaper and those dependencies
updated, and use media you trust.

The control interface uses a Unix socket restricted to the current user, with
bounded messages and client timeouts. State and preferences use private files.
Those measures do not protect data from another process already running as you.

## Network access

Local image browsing needs no online account. Opening Wallhaven performs HTTPS
searches and thumbnail requests to Wallhaven; downloading a wallpaper fetches
the original into your chosen library's `Wallhaven/` directory. A `.source.json`
file records its source links. Remote artwork retains its original rights.
Opening a source link uses your system browser.

The documentation site loads an analytics script from `stats.barrulus.com`,
configured for Ballpaper. That service receives analytics requests from your
browser. Search itself runs locally using a static index. Fonts and all other
site assets are served with the site. GitHub Pages may also process ordinary
hosting request logs under its own policies.

## Build and publication safeguards

Dependencies are pinned in `flake.lock`. GitHub Actions are pinned to commit SHAs;
Dependabot proposes updates for review. The Hugo download is checked against a
fixed SHA-256 before execution. CI scans Git history for secrets and runs package
tests. Publishing jobs run only for the canonical repository's main branch;
pull-request jobs do not receive the Cachix write token or Pages write permissions.

These controls reduce specific risks; they do not constitute an application
security audit. Nix input updates and vendored code still need maintainer review.
