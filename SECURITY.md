# Security policy

Ballpaper is a development preview. Security fixes target the current `main`
branch; older commits and unofficial binary packages are not maintained releases.

Please report suspected vulnerabilities through
[GitHub private vulnerability reporting](https://github.com/weegulus/ballpaper/security/advisories/new).
Include the affected commit, reproduction steps, expected and observed behaviour,
and potential impact. Use a minimal synthetic sample instead of private files.
Do not publish exploit details in an issue while a report is being investigated.

Ballpaper runs as the desktop user and does not sandbox native media decoders or
video helpers. Treat untrusted media accordingly. See
[security and privacy](docs/security.md) for current boundaries and network use.

Repository administrators should keep secret scanning and push protection on,
review workflow and dependency changes, and rotate a leaked credential at its
issuer before removing it from Git history. Never put Cachix upload tokens,
DNS API credentials or GitHub tokens in source, logs, issue bodies or screenshots.
