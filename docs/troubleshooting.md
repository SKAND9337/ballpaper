# Troubleshooting

## The app cannot open a window

Run from a terminal inside your Wayland session and read the reported error.
Check that `WAYLAND_DISPLAY` and `XDG_RUNTIME_DIR` belong to that session. Use
the installed Nix wrapper, such as `./result/bin/ballpaper`, rather than moving
a raw executable elsewhere. Ballpaper needs an OpenGL ES-capable graphics stack.

## A wallpaper does not appear

```sh
ballpaperctl outputs
ballpaperctl status
```

`apply` queues a load; `status` reports completion or an output-specific error.
Check the file exists, is readable and is a supported image or video. An existing
wallpaper service can cover Ballpaper's background surfaces. Disable that provider
in your own desktop configuration before testing Ballpaper.

For service diagnostics, stop your own running Ballpaper daemon and launch
`ballpaperd` in a terminal. Do not start a second daemon in the same session.
Keep any error output when filing an issue.

## Video or palette generation fails

Video playback requires mpvpaper/libmpv and FFmpeg; palette generation requires
Hellwal 1.0.9 or newer. The Nix package provides helper paths automatically.
Other packages must put them on PATH and install `ballpaper-helper` alongside the
commands. Video decoding depends on codecs and hardware support. Videos start
muted; adjust the picker controls or use `ballpaperctl unmute OUTPUT`.

## Glass is translucent but not blurred

Desktop blur requires `ext-background-effect-v1` and a compositor policy that
allows it. Appearance reports protocol availability. Use Wallpaper backdrop for
Ballpaper's own blur of the selected local image, or configure your compositor's
blur rules. Neither a software test nor protocol advertisement proves that your
compositor will apply desktop blur.

## Settings or the selected library seem wrong

Check the [configuration paths](configuration.md), command-line overrides and XDG
environment variables. Layer settings are read on launch, so close and reopen an
existing layer after changing its saved configuration. The main picker and layer
picker have distinct behaviour and settings.

## Reporting a bug

Open an issue at [weegulus/ballpaper](https://github.com/weegulus/ballpaper/issues)
with your commit/version, compositor, GPU, install method, reproduction steps and
relevant logs. Remove private paths, downloaded artwork and credentials first.
For a possible security vulnerability, follow the [security policy](security.md)
instead of posting exploit details publicly.
