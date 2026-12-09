# Configuration

Ballpaper stores preferences per user and honours the XDG base directories.
Prefer the app's settings pages to editing files while it is running.

## Files and directories

| Default location | Purpose |
| --- | --- |
| `~/.config/ballpaper/picker.json` | Last main-picker view |
| `~/.config/ballpaper/layer.json` | Selector layouts and saved library |
| `~/.config/ballpaper/appearance.json` | App glass, blur and opacity |
| `~/.config/ballpaper/transitions.json` | Image effects and reveal timing |
| `~/.local/state/ballpaper/state.json` | Wallpaper assignments |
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

Hellwal templates normally live in `~/.config/hellwal/templates/`. Applying a
palette renders them under `~/.cache/hellwal/`. Applications need to be configured
to read those exported files. Ballpaper does not run application reload commands.
See the [colour commands and template example](../README.md#command-line).

## Migrating from Papers

The old commands `papers`, `papersd` and `papersctl` remain compatibility aliases.
On first use, saved settings and state from the old `papers` directories are
copied to `ballpaper`, preserving the originals and existing Ballpaper settings.
Thumbnail caches regenerate. Update compositor rules to match app ID `ballpaper`.
