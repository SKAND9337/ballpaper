# Configuration

Ballpaper stores preferences per user and honours the XDG base directories.
Prefer the app's settings pages to editing files while it is running.

## Files and directories

| Default location | Purpose |
| --- | --- |
| `~/.config/ballpaper/buckets.json` | Overlapping buckets, active bucket, rotation intervals/order and workspace assignments |
| `~/.config/ballpaper/picker.json` | Last main-picker view |
| `~/.config/ballpaper/layer.json` | Selector layouts and saved library |
| `~/.config/ballpaper/appearance.json` | App glass, blur, opacity and colour source |
| `~/.config/ballpaper/noctalia-ui.template.json` | Input template registered with native Noctalia |
| `~/.config/ballpaper/noctalia-ui.json` | Incoming resolved Noctalia application colours |
| `~/.config/ballpaper/transitions.json` | Image effects and reveal timing |
| `~/.config/ballpaper/theme.json` | Enabled theme targets, automatic updates and Hellwal style |
| `~/.config/noctalia/palettes/ballpaper.json` | Generated Noctalia dark/light and terminal palette |
| `~/.local/state/ballpaper/state.json` | Wallpaper assignments, workspace history and rotation pause state |
| `~/.local/state/ballpaper/palette.json` | Light and dark colour palettes |
| `~/.cache/ballpaper/` | Thumbnails and downloaded preview data |

Override the roots with `XDG_CONFIG_HOME`, `XDG_STATE_HOME` and `XDG_CACHE_HOME`.
The control socket is private to your user and keyed by `WAYLAND_DISPLAY` under
`XDG_RUNTIME_DIR`; `BALLPAPER_SOCKET` overrides it for isolated testing.

## Desktop shortcuts

Bind the installed command `ballpaper --layer` in your compositor. Choose an
unused key combination. See the [hotkey examples](../README.md#launch-from-a-hotkey)
for Umbriel, Niri and Hyprland; syntax depends on your compositor version.
Ballpaper does not edit these files for you.

The `--directory`, `--output` and `--view` options choose values for a particular
invocation. Run `ballpaper --help` for accepted options.

## Colours and templates

To use Noctalia's colours inside Ballpaper, start native Noctalia and choose
**Appearance → Colour source → Noctalia → Save**. The app registers its template
through Noctalia's IPC and follows palette and application light/dark changes
while open. **Connect / refresh Noctalia** retries setup. **Built-in** restores
Ballpaper's own colours. Noctalia's selected theme is unchanged by connecting.
Missing or invalid updates retain the last valid palette, with built-in colours
used until the first valid export. Theme-linked borders also use this source;
custom border colours are independent.

For scripted setup, run `ballpaperctl appearance connect-noctalia`, then
`ballpaperctl appearance source noctalia` before opening Ballpaper. The connection
owns only `theme.templates.user.ballpaper_ui` in Noctalia's persisted overrides.
It requires native Noctalia's `config-set` and `templates-apply` commands.

Hellwal templates normally live in `~/.config/hellwal/templates/`. Applying a
palette renders them under `~/.cache/hellwal/`. Applications need to be configured
to read those exported files. The Hellwal target does not run application reload commands.
See the [colour commands and template example](../README.md#command-line).

**Colours → Apply theme** lets you enable Noctalia and/or Hellwal templates.
**Apply now** exports the edited palette. The Noctalia target writes `ballpaper.json`
and runs `noctalia msg color-scheme-set custom ballpaper` to activate and refresh it.
Its path uses `NOCTALIA_CONFIG_HOME/noctalia` before `XDG_CONFIG_HOME/noctalia`.

**Follow wallpaper changes** is off by default. Once enabled, successful
wallpaper applies, including automatic rotation and workspace changes, trigger generation; picker browsing and startup/display
restoration do not. Automatic updates also refresh the shared saved palette;
Apply now reloads it unless you have an explicit preview or unsaved colour edit.
The automatic style is independent of the preview style. See [automatic theme updates](../README.md#noctalia-and-automatic-theme-updates)
for commands, multi-display behavior and error reporting.

**Saved Noctalia palettes** on the same page restores the named palette and optional
theme mode saved on a wallpaper favourite in Noctalia. Without a saved palette the
active colours remain unchanged. It is off by default and takes precedence over
automatic Noctalia palette generation, independently of **Follow wallpaper changes**.
Use `ballpaperctl colors noctalia-saved on|off` to configure it from the CLI.
Native Noctalia's merged config export and colour-scheme IPC are required;
wallpaper-generated Noctalia schemes are left unchanged and reported in theme status.

**Colours → Image** stores per-image hue, saturation, brightness and contrast in
`~/.config/ballpaper/image-adjustments/`. Preview, automatic accent matching, reset
and original comparison are drafts until **Save** or **Save & apply**. The latter
also selects the wallpaper. Still-image files remain unchanged. See
[image adjustments](../README.md#adjusting-an-image-to-your-theme) for details.

## Migrating from Papers

The old commands `papers`, `papersd` and `papersctl` remain compatibility aliases.
On first use, saved settings and state from the old `papers` directories are
copied to `ballpaper`, preserving the originals and existing Ballpaper settings.
Thumbnail caches regenerate. Update compositor rules to match app ID `ballpaper`.

## Buckets and workspace identity

Workspaces from previous sessions remain listed while they have a saved wallpaper
assignment. Click **Remove** on an unavailable workspace card to delete its saved
assignment and remove the card. This keeps your wallpaper files and buckets intact.

Bucket edits save immediately and are picked up by the daemon within a second.
Intervals are whole seconds, from 1 to 31536000; zero disables rotation. The library
folder recorded when editing buckets supplies the **All wallpapers** catch-all.
`ballpaperctl buckets directory PATH` changes that folder for scripted setup.

Each bucket has a **Layer picker style** dropdown. **Use default** follows the
layout chosen on the Layer picker page; other choices override it for that bucket.
The picker uses the current workspace's assigned bucket when available. Switching
layouts inside the picker also remembers the choice for that bucket. Layout size
and appearance settings remain shared. `--view` overrides the initial layout for
one launch. Script with `ballpaperctl buckets picker BUCKET fan` (or `default`).

Named Umbriel assignments use the global workspace name, even when it is numeric.
Unnamed workspaces use their immutable `ws-*` identity scoped to the compositor
session; output and index are never the stored identity. Named assignments survive
a compositor restart; unnamed ones require reassignment in a new session.
See [buckets and rotation](../README.md#buckets-workspaces-and-automatic-rotation)
for UI steps, commands, timer behaviour and overview limitations.

Workspace arrivals use a background crossfade to the workspace's saved
wallpaper. The **Workspace fade** slider on Workspaces saves its duration immediately,
from instant to 5000 ms (default 300 ms). Script with
`ballpaperctl workspaces transition 750`. This controls Ballpaper's wallpaper fade,
not the compositor's workspace animation. Workspace arrivals do not advance the
rotation sequence. Scheduled changes keep the configured wallpaper effect,
rendered behind application windows. Workspace
tracking currently supports Umbriel; rendering uses standard layer-shell surfaces.
