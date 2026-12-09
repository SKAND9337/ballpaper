# Development and testing

## Build from source

```sh
git clone https://github.com/weegulus/ballpaper.git
cd ballpaper
nix develop path:.
meson setup build
meson compile -C build
meson test -C build --print-errorlogs
```

The project uses C++23 and Meson. The native UI library is vendored; no sibling
checkout is required. `nix/package.nix` lists the build dependencies. Runtime
helpers and their licences are described in [THIRD_PARTY.md](../THIRD_PARTY.md).

## Check an installed package

```sh
nix flake check path:. --print-build-logs
nix build path:.
nix develop path:.#ci --command bash scripts/ci/integration.sh
```

The Nix derivation runs the eight Meson test suites. Flake checks also verify the
installed command wrappers, compatibility aliases, helper and desktop entry.
The integration runner uses the installed package under a private headless Sway
session, with synthetic media and isolated configuration. It checks image pixels,
two outputs, rotation/scaling, video controls, restart recovery, palette export,
clipboard input and the picker. It never connects to your live desktop.

The CI shell selects software Mesa and a known font configuration so the same
test can run on GitHub-hosted Linux runners. It does not test hardware acceleration.
The other tests and manual compositor checks are listed in the
[complete reference](../README.md#validation-and-remaining-work).

## Website and workflow checks

```sh
bash scripts/ci/website.sh
nix develop path:.#ci --command bash scripts/ci/policy.sh
```

The website gate downloads a checksum-pinned Hugo build, treats warnings as
errors, and checks generated links, anchors, assets, search entries and domain
configuration. It uses Linux x86-64; interactive Hugo previews can run on other
platforms with the same Hugo version.

CI validates pull requests and main pushes, with a weekly scheduled run. A single
`Required checks` result collects the website, workflow/secret scan, both native
Nix builds and CodeQL analysis for C/C++ and Actions. Only main
publishes Pages or pushes successful packages to Cachix. The website may deploy
independently of application build failures.

Read [CONTRIBUTING.md](../CONTRIBUTING.md) before submitting changes. Maintainers
can find the one-time service setup in [INFRASTRUCTURE.md](../docs/INFRASTRUCTURE.md).
