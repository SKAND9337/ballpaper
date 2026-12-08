# Papers

A standalone native Wayland wallpaper application, based on the product and
interaction design of **[skwd-wall by liixini](https://github.com/liixini/skwd-wall)**.
Papers targets Umbriel, Niri and Hyprland. It runs inside an existing session;
there is no compositor fork, Noctalia service or replacement session to launch.

This is a working development preview. The full scope remains in [DESIGN.md](DESIGN.md).

## Run

With Nix, from this directory:

```sh
nix run path:. -- --directory "$HOME/Pictures/Wallpapers"
```

For a fullscreen wallpaper-only layer on the active display:

```sh
nix run path:. -- --layer
# Choose a specific display or folder:
nix run path:. -- --layer --output DP-1 --directory "$HOME/Pictures/Wallpapers"
```

Open **Settings → Selector** in the app (or press **F2**, or run `papers --settings`).
Set the band's height and vertical position, slice gaps, angle, corner radius,
border width and border colour. Zero radius gives straight corners; zero border
width disables borders. Sizes are logical pixels, height is a percentage of the
screen, and position runs from 0% (top) to 100% (bottom). The slice edges lean
while the wallpaper stays upright. Transparent gaps and space outside the band
show the desktop underneath.

**Save** persists the style and current library. **Save & try layer** saves and
opens the selector; Escape closes it and returns to settings. The selector has no
controls or decoration. Hover, arrows and wheel browse; the expanded selection
always occupies the centre and neighbouring slices move around it. Hover selects
once per slot entry, avoiding repeated advances as images move under the pointer.
**Enter or left click** applies the selection to that display and closes;
**Escape** cancels. Clicking a gap does not apply anything. Videos use still
thumbnails while browsing. An empty/unreadable library reports an error in the
terminal. The regular window remains available for search, Wallhaven and colours.

Settings are stored in `$XDG_CONFIG_HOME/papers/layer.json` (normally
`~/.config/papers/layer.json`). They are read on each launch; existing open layers
keep their current settings. `--directory` overrides the saved library for that
invocation. Defaults preserve the original full-height, gapless, straight slices.

### Glass and app transparency

Open **Settings → Appearance** or press **F3**. The app uses NoTaker-inspired
glass buttons with tinted gradients, soft reflections, fine rims and hover/press
feedback. Switch **Button finish** to **Flat** if preferred.

Drag **Background opacity**, use its minus/plus buttons, or press Left/Right
for five-percentage-point steps. Home/End select 0%/100%. Changes preview live;
**Save** (Ctrl+S) keeps them and **Revert** restores your last save. Backgrounds
start at 75% opacity; text, controls, colour swatches and wallpapers remain opaque.
This affects the main app, not wallpaper rendering or the wallpaper-only layer.
Settings live in `$XDG_CONFIG_HOME/papers/appearance.json`.

Like NoTaker, Papers supplies transparency; desktop blur is supplied by the
compositor. Where supported, configure its blur rule for app ID `papers`.
No compositor configuration is changed automatically.

### Launch from a hotkey

Bind `papers --layer` in your compositor. The main window need not be running.
Use the installed executable or an absolute path such as
`/home/barrulus/dev/papers/result/bin/papers`. Choose an unused shortcut; these
examples use **Super+Shift+W** and do not modify your compositor configuration.

Umbriel, in its existing `[keybinds]` table:

```toml
"Mod+Shift+W" = { action = "spawn papers --layer", repeat = false }
```

Niri, inside its existing `binds` block ([upstream binding examples](https://github.com/YaLTeR/niri/blob/main/resources/default-config.kdl)):

```kdl
Mod+Shift+W repeat=false { spawn "papers" "--layer"; }
```

Hyprland, matching the Lua configuration used by the test VM:

```lua
hl.bind("SUPER + SHIFT + W", hl.dsp.exec_cmd("papers --layer"))
```

Older Hyprland configurations using `.conf` syntax use:

```ini
bind = SUPER SHIFT, W, exec, papers --layer
```

Or build an installable package, then run its picker:

```sh
nix build path:.
./result/bin/papers
```

The picker starts `papersd` when you first apply a wallpaper. Closing the picker
leaves the service and wallpaper running. No login configuration is changed.
Stop Papers' wallpapers with `./result/bin/papersctl stop`; this clears saved
assignments but keeps the service available. Terminating `papersd` preserves its
assignments, which it restores on its next start.

An existing wallpaper provider can cover Papers' background surfaces. Disable
that provider in its own configuration for testing; Papers does not terminate
another application's services. See [the VM checklist](docs/VM_TESTING.md) for
the existing desktop test VM.

## Available in this preview

- Native Slices and paged grid views, folder selection by path, recursive local
  browsing, asynchronous thumbnails, name search and keyboard navigation.
- PNG, JPEG and WebP images, per-display assignments, cover/contain/stretch/centre
  fitting, a 300 ms image crossfade, reconnect handling and restart restoration.
- Local MP4, MKV, WebM, MOV and M4V video through supervised **mpvpaper/libmpv**;
  looping, thumbnails, per-display pause/resume, mute and volume. Videos start
  muted. Image/video handoffs do not yet crossfade.
- Wallhaven SFW search, paged results, thumbnail caching and full-resolution
  downloads to the chosen library's `Wallhaven/` directory. Each download has a
  `.source.json` companion containing its source links. Wallpaper artwork retains
  its original rights; it is not covered by Papers' MIT licence.
- Hellwal generation with comfort, classic, neon and monochrome styles, 16
  editable colour slots, separate light/dark edits, a live sample and saved
  palettes. **Apply theme** exports your edited colours through Hellwal templates.
  Preview generation does not render templates or change terminal colours.
- JSON command-line control, bounded image decoding, failed-load recovery,
  atomic private state files and cancellation of helper work on shutdown.

Keyboard: **Ctrl+L** edits the folder, **Ctrl+F** searches, **arrows** select,
**Enter** applies, **G** switches gallery layout, **C** opens Colours, **W** opens
Wallhaven and **Ctrl+A/Ctrl+V** replaces or pastes text in editable fields. **Escape** dismisses the current editor/view or closes the picker.
Wallhaven searches run on Enter. In Colours, **Page Up/Down** changes the role
page, **Enter** edits the first visible role, **L** toggles light/dark, **G**
generates a new palette and **Ctrl+S** saves. Click any swatch to edit that role.

## Command line

Start `papersd` in a terminal when diagnosing service errors. `papersctl apply`
queues a load; `papersctl status` reports completion or a per-output error.

```sh
papersd
papersctl outputs
papersctl apply /absolute/path/image.jpg --output DP-1 --mode cover
papersctl apply /absolute/path/movie.mp4 --output DP-1
papersctl pause DP-1
papersctl resume DP-1
papersctl unmute DP-1
papersctl volume 30 DP-1
papersctl status
papersctl stop DP-1

papersctl colors generate /absolute/path/image.jpg neon
papersctl colors set color4 '#b5c7ff'
papersctl colors mode light
papersctl colors show
papersctl colors apply
```

Omitting an output targets all current displays. Colour commands do not require
the wallpaper service. They read/write the same palette as the picker.

Hellwal templates belong in `$XDG_CONFIG_HOME/hellwal/templates/` (normally
`~/.config/hellwal/templates/`). For example, a file containing
`accent=#%%color4.hex%%` exports the edited colour to the same filename under
`$XDG_CACHE_HOME/hellwal/`. `%%wallpaper%%` retains the original wallpaper path.
Background aliases `color0`; foreground, cursor and border alias `color15`.
The editor/export currently covers the 16 slots and these aliases, not Hellwal's
additional comfort-mode special variables. Applications must be configured to
consume the exported files; Papers does not run reload scripts or change terminal
colours. Existing Matugen palettes remain readable but must be regenerated with
Hellwal before export; Matugen template syntax is not compatible.

State lives in `$XDG_STATE_HOME/papers/` (normally `~/.local/state/papers/`).
`state.json` stores wallpaper assignments; `palette.json` stores both colour modes.
Cache files live in `$XDG_CACHE_HOME/papers/` (normally `~/.cache/papers/`).
The control socket is private to the user and keyed by `WAYLAND_DISPLAY` under
`XDG_RUNTIME_DIR`. `PAPERS_SOCKET` can override it for isolated tests.

## Build without Nix

Papers uses C++23, Meson, Ninja, Wayland/EGL/GLES, Cairo/Pango,
FreeType/HarfBuzz/Fontconfig, GLib/GIO, xkbcommon, libwebp, libcurl,
nlohmann/json and stb (including `stb_image_resize2.h`). Install the Wayland
scanner and protocol development files too. These are not GTK or Qt widgets.

```sh
meson setup build --buildtype=release --prefix=/usr/local
meson compile -C build
meson test -C build --print-errorlogs
meson install -C build
```

For development with the pinned Nix dependencies:

```sh
nix develop path:.
meson setup build --buildtype=debugoptimized
meson compile -C build
./build/papers
```

The Nix package includes runtime paths for mpvpaper, FFmpeg and Hellwal. Other
packaging must put these helpers on `PATH`. Image browsing/rendering works
without them; videos need mpvpaper and FFmpeg, and colour generation needs
Hellwal 1.0.9 or newer. Clipboard paste uses `wl-paste` from wl-clipboard; source links use
`xdg-open`. The Nix package uses headless FFmpeg to avoid SDL player dependencies.
`papers-helper` is an internal launcher and must be installed beside
the executables. It ensures supervised helpers die if their owning process dies.

The native UI library is vendored at a pinned revision from Noctalia. No sibling
checkout or installed shell is needed to build or run Papers. Original Papers
code is MIT licensed; see [THIRD_PARTY.md](THIRD_PARTY.md) for source ancestry,
asset notices and the separately distributed helpers' licences.

## Validation and remaining work

```sh
nix develop path:. --command meson test -C build --print-errorlogs
nix develop path:. --command python3 tests/integration.py
nix develop path:. --command python3 tests/slices.py
nix develop path:. --command python3 tests/appearance.py
nix develop path:. --command python3 tests/integration.py --online
```

The integration test creates its own headless compositor and temporary state;
it does not connect to the user's desktop. It covers two outputs, rotation and
fractional scale, pixel output, load failures, reconnect/restart restoration,
video frames and controls, real Hellwal template output, picker interaction and
small-window screenshots. The optional online run tests real Wallhaven search,
thumbnail loading, download and application. Reports and screenshots are printed
under `/tmp/papers-integration-*`. Set `PAPERS_TEST_BIN` to an installed package
bin directory to test it instead of `build/`. `tests/compositors.py` accepts
explicit target-compositor binaries for private Umbriel/Niri/Hyprland sessions.

Umbriel and Niri have also passed isolated image, video playback/control and
picker smoke checks, including the installed package. The fullscreen layer also
passes isolated Umbriel and Niri pixel, hover/click, keyboard, cancellation and
output-targeting checks. Hyprland
needs the planned VM/manual run: the nested test compositor failed during its
own backend startup. The tested package closure contains no GTK or Qt libraries. Multi-GPU, suspend/resume and real audio routing remain
manual checks. Synthetic video tests do not prove codec or hardware-decoder
coverage.

Wallpaper Engine scenes/properties, Workshop discovery, playlists/schedules,
additional picker layouts, richer metadata/favourites, colour preset management,
advanced effects and broader transition support remain work to do. The current
preview is not full skwd parity. See [scene-renderer evaluation](docs/SCENES.md)
for the dependency and compatibility work needed before enabling scenes.
