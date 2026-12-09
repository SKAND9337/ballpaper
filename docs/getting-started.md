# Your first wallpaper

## Choose a library

Launch Ballpaper inside your Wayland session:

```sh
ballpaper --directory "$HOME/Pictures/Wallpapers"
```

The directory is browsed recursively. Press **Ctrl+L** to change it, or **Ctrl+F**
to search filenames. Use a folder you can read; your original images stay in place.

## Browse and apply

Hover or use the arrow keys and mouse wheel to browse. **Space** previews the
whole image; **Escape** returns to the picker. Click or press **Enter** to apply.
Choose an output in the picker when you want to change only one display.

The eight layouts are Slices, Depth, Wall, Hex, Sandy, Hand, Collection and Fan.
Press **1–8** to select a layout or **G/Tab** to cycle. Your selected wallpaper,
search and display target stay selected when you switch.

**F11** toggles fullscreen. Start with `--windowed` for a regular window.
Closing the picker leaves the wallpaper daemon running.

## A quick desktop picker

```sh
ballpaper --layer
ballpaper --layer --view fan
```

The layer shows wallpaper cards over your desktop. Click or press Enter to apply
and close; Escape cancels. Add `--output DP-1` to choose a particular output.
Bind `ballpaper --layer` to a shortcut in your compositor for quick access.

## Make it yours

Open Settings or use these shortcuts:

| Shortcut | Page | What it changes |
| --- | --- | --- |
| F2 | Selector | Layout and per-layout styling |
| F3 | Appearance | Glass, frosting and app background opacity |
| F4 | Effects | Image transitions and window reveal timing |
| C | Colours | Hellwal palette generation and editing |
| W | Wallhaven | Online SFW search and downloads |

Use each settings page's **Save** control to keep your changes. Previewing a
transition does not apply a wallpaper. Palette generation previews colours;
**Apply theme** exports them through your Hellwal templates.

See the [complete usage guide](../README.md) for individual layout controls,
keyboard shortcuts, video playback and the command-line interface.

## Stop wallpapers

```sh
ballpaperctl stop
```

This clears saved assignments but leaves the service available. Closing the picker
does not stop wallpapers. Terminating the daemon preserves its saved assignments,
which it restores next time it starts. Ballpaper does not change login autostart
configuration or terminate other wallpaper applications.
