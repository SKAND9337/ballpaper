# Install Ballpaper

Ballpaper is a development preview. Native development packages are available for
the distributions below. Nix builds use dependencies pinned in `flake.lock` and
support both x86-64 and ARM64 Linux. There is no stable release yet.

## Development downloads

Use the [development downloads page](https://ballpaper.dev/downloads/) for direct
packages for **CachyOS**, **Fedora 45**, **Ubuntu 26.04 LTS**, **Debian 13** and
**Arch Linux**. Native packages target x86_64; Nix also supports ARM64.
Download the package matching your exact distribution, then use the installation
command shown on its card. Your package manager resolves the runtime libraries.

These unsigned snapshots are published to the rolling
[development prerelease](https://github.com/weegulus/ballpaper/releases/tag/development)
only after the source, package, clean-install, Wayland and other CI checks pass.
You do not need a GitHub account to download them. They are individual packages,
not an automatic-update repository; download a newer snapshot to update.

Download `SHA256SUMS` and `source.json` from the same release. From the downloads
directory, verify the files you downloaded:

```sh
sha256sum --check --ignore-missing SHA256SUMS
```

Keep `source.json` with your package to record its exact commit. If verification
fails while a new snapshot is being published, download the package and checksums
again. The matching `ballpaper-source.tar.gz` includes the packaging recipes.

Images, transitions, native FFmpeg video playback and the default colour generator are included. Optional tools
are resolved from `PATH`: metadata and video thumbnails use **FFmpeg** tools,
YouTube discovery/downloads use **yt-dlp**, optional Hellwal generation styles use **Hellwal**,
clipboard support uses **wl-clipboard**,
and opening links uses **xdg-utils**. Install those separately where your distro
provides them; Noctalia colour following needs native Noctalia running. The native
packages do not require a Noctalia shell for normal wallpaper use.

## Build with Nix

Install [Nix](https://nixos.org/download/) and enable `nix-command` and `flakes`.
Clone the repository, then run from that checkout:

```sh
git clone https://github.com/weegulus/ballpaper.git
cd ballpaper
nix build path:.
./result/bin/ballpaper --directory "$HOME/Pictures/Wallpapers"
```

The first build may download and compile dependencies. Keep `flake.lock` to use
the tested dependency versions. You can also run without a `result` link:

```sh
nix run path:. -- --directory "$HOME/Pictures/Wallpapers"
```

For a persistent command on your PATH:

```sh
nix profile install .
ballpaper --directory "$HOME/Pictures/Wallpapers"
```

Nix wraps the installed commands with paths to the video, palette and clipboard
helpers. Do not copy just the executable out of the Nix store.

## Binary cache

The public [ballpaper cache](https://ballpaper.cachix.org) serves signed builds
published by main-branch CI. Enable it before building:

```sh
cachix use ballpaper
```

Alternatively, Nix can ask you to trust the cache URL and public signing key
declared in `flake.nix`. An upload token or Cachix account is not needed to read
this public cache. A source revision not yet uploaded by CI still builds locally.

## Compatibility

Use an existing Wayland session with layer-shell support. Ballpaper targets
Umbriel, Niri and Hyprland. It does not launch or replace your compositor.
The automated smoke test uses an isolated headless Sway session; that is not a
substitute for testing every desktop, GPU or codec. Hyprland and hardware-specific
behaviour still need manual validation. Desktop blur depends on compositor
protocol support and policy; translucent controls remain available without it.

Ballpaper does not provide a native Windows, macOS or X11 backend. Wallpaper Engine
scenes and Workshop discovery are not enabled; see the [scene evaluation](scenes.md).

## First launch

Start with a folder containing PNG, JPEG or WebP images. Local video formats include
MP4, MKV, WebM, MOV and M4V, subject to the installed mpv/FFmpeg codec support.
Videos start muted. The picker starts `ballpaperd` when you apply a wallpaper;
closing the picker leaves that wallpaper running.

Read [Your first wallpaper](getting-started.md) next. For a non-Nix source build,
see [development and testing](development.md).
