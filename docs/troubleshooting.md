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

## Niri's overview still shows the old wallpaper

The wallpaper inside each workspace and the backdrop behind the overview are
separate layer-shell surfaces. Ballpaper updates its `ballpaper` surface; it does
not change the image owned by Noctalia, swaybg or another backdrop provider.
Use `niri msg layers` and your `place-within-backdrop` rules to identify that
provider. This is separate from wallpaper transitions and picker departures.

For one stationary wallpaper shared by desktop and overview, Niri supports:

```kdl
layer-rule {
    match namespace="^ballpaper$"
    place-within-backdrop true
}
layout {
    background-color "transparent"
}
```

Merge these settings into your existing configuration and disable the competing
backdrop provider in its own settings. The exact namespace match leaves the
picker and transition overlays alone. The wallpaper stays stationary as the
workspaces zoom; this does not create a separately blurred duplicate. Keeping
the screenshot-style blurred backdrop requires its provider to follow the same
wallpaper explicitly. See [Niri's backdrop documentation](https://niri-wm.github.io/niri/Overview.html#backdrop-customization).

## Video or palette generation fails

Video playback uses linked FFmpeg libraries and tries hardware decoding with a
software fallback. `ballpaperctl status` includes the active decoder and audio
errors under each output's `video` field. Audio needs a PulseAudio-compatible
server (including PipeWire Pulse). YouTube search/download needs yt-dlp and
FFmpeg tools; palette generation needs Hellwal 1.0.9 or newer. The Nix package provides helper paths automatically.
Other packages must put them on PATH and install `ballpaper-helper` alongside the
commands. Video decoding depends on codecs and hardware support. Videos start
muted; adjust the picker controls or use `ballpaperctl unmute OUTPUT`.

## Glass is translucent but not blurred

Desktop blur requires `ext-background-effect-v1` and a compositor policy that
allows it. Appearance reports protocol availability. Configure your compositor's
blur rules to allow it. Neither a software test nor protocol advertisement proves that your
compositor will apply desktop blur. When client blur is unavailable, Ballpaper
uses a darker tint inside glass controls as Frosting increases; body opacity
stays unchanged. Frosting 0 retains clear translucency. Current Niri versions
support client blur regions, so this is a capability/version distinction rather
than an inherent Niri limitation.

## The wallpaper appears twice through Ballpaper

Ballpaper no longer draws an image inside the window. Adjust **App Settings →
Background opacity** to see the desktop through the app's panels. Old desktop and
custom app backdrop settings are ignored and removed the next time appearance is
saved.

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

## Native file chooser does not open

Ballpaper uses the desktop FileChooser portal for folders, bucket files and fixed
workspace wallpapers. The session needs `xdg-desktop-portal` and a backend that
provides FileChooser (for example GTK or your desktop's file-manager portal).
The app reports portal errors in its status line. Ctrl+L still accepts a library
folder path directly. Cancelling a chooser leaves your configuration unchanged.

## Workspaces are missing after updating Ballpaper

The Workspaces page reads named and unnamed workspaces directly from Umbriel and
updates automatically. Unnamed workspaces appear as Workspace 1, Workspace 2, and
so on, with their current display and window count. Assignments still use stable
workspace identities when those displayed positions change.

If the app reports that the wallpaper service is older, choose **Restart service**
on that page. This starts the `ballpaperd` beside the app and restores saved
wallpapers and assignments. An older service does not prevent workspace browsing.
If a session supervisor keeps launching the older version, update its startup
command to point at the new build. Connection failures are reported separately
from an empty workspace list.
