# Wallpaper Engine scene evaluation

Scene support remains part of Ballpaper's scope. It is **not enabled in this preview**.
A generic "launch a process" button would not establish scene compatibility,
readiness, recovery or editable properties.

## Candidate inspected

[Almamu/linux-wallpaperengine](https://github.com/Almamu/linux-wallpaperengine),
source revision `a0ddce586e9ff12e9d31ca6b103f6036cc1b68fe`, and the locked Nix
package `0.0.1-unstable-2026-10-30` were inspected on 2026-12-08.
The packaged executable's `--help` ran successfully. No real Workshop scene
library is installed in the default Steam locations on this host, so no scene
compatibility claim is made.

The renderer is C++/OpenGL and GPL-3.0. It supports scene, video and web project
formats, local project directories, `--list-properties`, repeated
`--set-property name=value`, per-output assignment, scaling and frame limits.
Its CLI exposes `--layer background`; this matters for Niri because the
renderer otherwise defaults to the bottom layer. This is a separate executable
candidate, not source to link into the MIT Ballpaper application.

## Dependency findings

The current package brings GTK through two indirect paths:

- GLFW → libdecor → GTK 3.
- SDL2 compatibility → SDL3 → Zenity → GTK 4.

It also bundles Chromium/CEF for web wallpapers (roughly 368 MiB for `libcef.so`
alone). The inspected upstream build config requires CEF unconditionally.
Adding the default package to Ballpaper would therefore compromise the requested
small native stack and GTK avoidance. It has not been added to Ballpaper's runtime.

The next evaluation should build a scene-only helper variant, make web/CEF
optional, remove unused dialog/decor dependencies, and test actual projects.
Keep the renderer outside Ballpaper's process. A suitable adapter needs:

1. Local `project.json` discovery and explicit classification of image/video,
   scene and web projects; unsupported types must remain clearly labelled.
2. A real readiness/error signal or verified frame output before replacing a
   working wallpaper, rather than treating a surviving PID as success.
3. Saved, typed scene property overrides and tested reload behaviour.
4. Parent-death cleanup, reconnect restoration and per-output ownership like
   the existing video adapter.
5. A scene corpus covering image layers, particles, effects, audio reaction,
   scripting and at least one deliberate unsupported/failure case on each
   target compositor.

Ballpaper's current video path remains independent of this work: native FFmpeg
decoding and Ballpaper's GLES background surfaces provide local playback without
the scene renderer or its GTK/CEF package closure.
