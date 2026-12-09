# Contributing to Ballpaper

Ballpaper is a working development preview. Open a focused pull request against
`main` describing the visible change and how you tested it. Keep existing user
work intact and include documentation when behaviour changes.

See [development and testing](docs/development.md) for the Meson, Nix, isolated
Wayland and website checks. CI runs on pull requests; publishing is reserved for
main. UI changes also need a real compositor check where practical. Headless
software rendering does not establish GPU, suspend/resume or codec coverage.

User guides live in `docs/`; the full usage reference remains in `README.md`.
The Hugo site reads those sources directly. Add published guides to
`website/data/navigation.toml`, then run `bash scripts/ci/website.sh`.
Do not commit generated HTML or build output.

Changes to Nix dependencies, vendored libraries, CI Actions and download pins need
review of the source, licences and upstream changes. Dependabot updates Action
pins; update `flake.lock` deliberately and validate it before merging.

Report vulnerabilities privately using [SECURITY.md](SECURITY.md).
