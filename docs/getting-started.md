# Your first wallpaper

## Choose a library

Launch Ballpaper inside your Wayland session:

```sh
ballpaper --directory "$HOME/Pictures/Wallpapers"
```

The directory is browsed recursively. Choose **Folder…** or press **Ctrl+L**
to edit the folder path, then choose **Open** (or press Enter). **Cancel** keeps
the current library. **Open** immediately saves the default folder for both the
app and `ballpaper --layer`; `~/Pictures/Wallpapers` is accepted. The command-line
`--directory` option overrides it for that launch only. Press **Ctrl+F** to search
filenames. Use a folder you can read; your original images stay in place.

## Browse and apply

Hover or use the arrow keys, **Z/X**, or mouse wheel to browse. Wheel bursts settle
promptly when you stop scrolling. **Space** previews the
whole image; **Escape** returns to the picker. Click or press **Enter** to apply.
Choose an output in the picker when you want to change only one display.

The library starts in Wall view. Open the **View** menu to choose another layout.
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
Pressing the shortcut again while the picker is open leaves that picker in place.

## Make it yours

Use the persistent sidebar to open **Layer picker**, **Appearance**, **Effects**,
or **Colours**. These shortcuts also work:

| Shortcut | Page | What it changes |
| --- | --- | --- |
| F2 | Layer picker | Layout and per-layout styling |
| F3 | Appearance | Glass, frosting and app background opacity |
| F4 | Effects | Image transitions and window reveal timing |
| C | Colours | Hellwal palette generation and editing |
| W | Wallhaven | Online SFW search and downloads |

Scroll long pages with the wheel, touchpad, scrollbar or Page Up/Down. The sidebar,
page tabs and bottom actions stay in place. Use each settings page's **Save**
control to keep your changes.

**Layer picker** shows a library of layouts. Choose a card, then drag within its
miniature screen to adjust position, height, size or angle. The remaining settings
have descriptions; **Fine controls** opens exact numbers when needed.
Depth, Sandy, Hand and Collection have **Selected card (orange)** controls below
the departure settings. Choose **Preview size → Independent**, set the preview's
width and height, and optionally choose **16:9** or **Monitor** proportions.
The blue cards retain their usual size. Choose **Save** to keep the layout.
For Fan, **Place focus** sets the origin and **Aim fan** points it toward any
spot in the miniature. **Fan opening** independently controls how wide it spreads.
Border colours have a visual picker. Check **Use theme colour** to select a
colour that follows the saved Ballpaper palette, or leave it unchecked for a
fixed custom colour. Hex input remains optional.

To match Noctalia, start the shell, open **Appearance**, scroll to **Colour source**,
choose **Noctalia**, and **Save**. Ballpaper connects automatically and follows its
application palette and light/dark mode. Use **Connect / refresh Noctalia** if the
shell was unavailable. **Built-in** restores Ballpaper's original colours. The
app backdrop is chosen separately, and theme-linked borders follow the saved source.

**Effects** shows searchable preview cards. Hover to play a preview, select a card
to edit it, or use **Remove** and **Add effects** to organise your library.
**Import effect…** accepts custom JSON/GLSL files; see [custom effects](custom-effects.md).

Previewing a transition does not apply a wallpaper. Palette generation previews colours;
**Colours → Theme targets** chooses Noctalia or Hellwal templates, and **Apply
now** exports the palette. Follow wallpaper changes is also configured there.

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
