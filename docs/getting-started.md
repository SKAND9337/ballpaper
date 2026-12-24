# Your first wallpaper

## Choose a library

Launch Ballpaper inside your Wayland session:

```sh
ballpaper --directory "$HOME/Pictures/Wallpapers"
```

Ballpaper includes subfolders. In **Library → Local**, choose **Folder…** to browse
for a folder, or press **Ctrl+L** to enter a path such as `~/Pictures/Wallpapers`,
then choose **Open**. The app saves that folder for both the Library and
`ballpaper --layer`. The command-line `--directory` option overrides it for that
launch only. Press **Ctrl+F** to search by name.

## Browse and apply

The Library opens in **Wall** view the first time you run Ballpaper. The outline
marks the selected wallpaper. Above the grid, use **All displays** to target
one display and **Fit** to adjust scaling.

![Wall view with the fjord selected in the bottom row and wallpaper controls below the grid](../website/assets/screenshots/view-wall.webp)

Click a wallpaper to apply it. To browse first, use the arrow keys, **Z/X**, or the
wheel. Choose **Preview** below the grid or press **Space** to see the whole
image. Use **Back** or **Escape** to return to the gallery. Choose
**Set wallpaper** or press **Enter** to apply the selected wallpaper.

Right-click a wallpaper for **Details**, **Download** and **Favourite & keep**
(Wallhaven), or the local favourite action. **Menu** or **Shift+F10** opens the
same menu for the selected image. Moving the pointer while this menu is open
keeps its target fixed; clicking outside closes it without applying a wallpaper.
For a downloaded Wallhaven image, open **Details → Edit local tags & notes**.
**Back** saves the active field before returning to the previous page.

To keep an image that arrived through a schedule, go to **Displays → Current Displays**.
This opens a preview and actions for each display,
even when the image is outside the active Library bucket. **Refresh** reads the
latest assignments. Actions always use the pictured image and its bucket's save
folder, so a schedule changing underneath the open view cannot switch the target.
Use the heart to add or remove a favourite, or open **Additional Settings** to
edit tags and notes. **Display Controls** groups the bucket, preview, history
and rotation lock for each monitor. Point at a glyph for its label.

Open **Video Wallpaper** to choose audio and battery behaviour. Drag the battery
slider or enter a whole percentage and press **Enter**. A limit of 0 disables
the threshold.

Open the layout menu above the grid (initially labelled **Wall**) to change views.
The nine layouts are Slices, Depth, Wall, Hex, Sandy, Hand, Collection, Fan and
Globe. Press **1–9** to select a layout or **G/Tab** to cycle. Your selected wallpaper,
search and display target stay selected when you switch.

The app starts in a regular window. **F11** toggles fullscreen;
`--layer` opens the fullscreen wallpaper selector.
Launching the app again activates its existing window; `--settings`, `--appearance`
and `--effects` open the requested page there. The layer picker remains separate.
Focus requests use Wayland activation and respect your compositor's focus policy.
Closing the picker leaves the wallpaper daemon running.

## A quick desktop picker

```sh
ballpaper --layer
ballpaper --layer --view hand
```

The layer shows wallpaper cards over your desktop. Click or press Enter to apply
and close; Escape cancels. Add `--output DP-1` to choose a particular output.
Bind `ballpaper --layer` to a shortcut in your compositor for quick access.
Pressing the shortcut again while the picker is open leaves that picker in place.

![The Hand layout spreads wallpaper cards over the desktop without the Library toolbar](../website/assets/screenshots/layer-hand.webp)

## Make it yours

Use the sidebar to open **Picker Styles**, **App Settings**, **Transitions**,
or **Theme colours**. The same pages have keyboard shortcuts.

| Shortcut | Page | What it changes |
| --- | --- | --- |
| F2 | Picker Styles | Layout and per-layout styling |
| F3 | App Settings | Glass, frosting and app background opacity |
| F4 | Transitions | Browse, import and preview transitions |
| C | Theme colours | Hellwal palette generation and editing |
| B | Buckets | Wallpaper collections and membership |
| W | Wallhaven | Discovery, searches, collections and account settings |

Scroll long pages with the wheel, touchpad, scrollbar or Page Up/Down. The sidebar,
page tabs and bottom actions stay in place. Use each settings page's **Save**
control to keep your changes. Bucket edits save immediately.

**Picker Styles** shows a library of layouts. Click **Use** to switch the
fullscreen picker and Library to one, or **Customise** to change how it looks. The
editor keeps a live preview beside three tabs: **Layout** (drag the preview to
change position, height, size or angle, or use the sliders), **Appearance**
(corners and borders) and **Animation**.

![Picker Styles with all nine layouts and the Globe card marked In use](../website/assets/screenshots/picker-styles.webp)

Depth, Sandy, Hand and Collection have a **Selected wallpaper** card in **Layout**.
**Selected size** offers **Same as other cards**, **Custom size** or **Fixed shape**.
Cards keep their proportions unless **Separate width & height** is selected.
Choose **Save** to keep your changes, or **Save & use** to keep them and switch to a
style that is not in use yet. The arrow beside a changed setting returns it to
its default, and leaving with unsaved changes asks what to do with them.
For Fan, **Fan centre** sets the origin and **Aim** points it toward any
spot in the preview. **Fan opening** independently controls how wide it spreads.
Border colours have a visual picker. Check **Use theme colour** to select a
colour that follows the saved Ballpaper palette, or leave it unchecked for a
fixed custom colour. Hex input remains optional.

Wallhaven, Bing Daily and YouTube are off by default, with their Library tabs greyed
out. Turn on the ones you want in **App Settings → Online sources**, then click **Save**.

In **App Settings → Sidebar logo**, choose a logo or the plain letter B, then
click **Save** to update the sidebar and your desktop launcher. The letter B
restores Ballpaper's original launcher icon.

App Settings previews changes as you make them. If you leave the page or close the window
before saving, Ballpaper asks whether to save them. **Cancel** returns to the page, and
**Don't Save** restores your saved settings.

To match Noctalia, start the shell, open **App Settings → Colour source**,
choose **Noctalia**, and **Save**. Ballpaper connects automatically and follows its
application palette and light/dark mode. Use **Connect / refresh** if the
shell was unavailable. **Built-in** restores Ballpaper's original colours.
Theme-linked borders follow the saved source.

**Transitions** shows searchable preview cards. Hover to play a preview, select a card
to edit it, or use **Hide** and **Add effects** to organise your library.
Role tags distinguish Departure, Expansion and Automatic swap.
In a layer picker, choose departure and expansion independently and watch them
on the **Animation** tab before saving. Both motions finish before the fullscreen hold
and window reveal. The chosen wallpaper stays intact throughout. Wallpaper
transitions play behind windows for automated swaps, and above the app for
Library and Wallhaven selections before revealing your windows again.
Open **Transition settings…** in the Library to choose the app’s effect. Its duration,
direction and window-reveal timing save immediately, separately from
**Automation → Swap transition**. Each scheduled bucket supports
a fixed interval or random range, entered in seconds.
**Import effect…** accepts custom JSON/GLSL files; see [custom effects](custom-effects.md).

Previewing a transition does not apply a wallpaper. Palette generation previews colours;
**Theme colours → Theme updates** lets you choose **Saved themes only** or
**Match every wallpaper**, then select the apps to recolour. The sentence at the
top describes the result. **Apply colours** applies the current palette now.
Use **Import Noctalia themes…** to copy your saved Noctalia wallpaper themes and
associations; no running Noctalia is required.

To tune an image itself, select it and choose **Edit image** (or press **I**).
Try automatic theme-accent matching, then refine hue, saturation, brightness and
contrast. **Show original** compares the preview. **Save & apply** keeps the edits
for that image and selects it as your wallpaper without rewriting the image file.

See the [complete usage guide](../README.md) for individual layout controls,
keyboard shortcuts, video playback and the command-line interface.

## Explore Wallhaven

Turn on Wallhaven in **App Settings → Online sources** first.

**Wallhaven → Discover** offers Latest, Toplist, Random and Most favourited.
**Match my display** sets a minimum resolution before opening Search. In
**Search**, choose categories, ratings, colour, resolution, aspect ratio and
sorting. SFW is the default. Name and save a search to reuse it from **Saved**.

Results use the same gallery layouts, effect selector and apply controls as
Library. **Details** shows wallpaper metadata, colours and tags, with **More like
this**, uploader browsing, source links and **Add to bucket…**. The **Wallhaven…**
button above results opens the pages, including **Account** and **Downloads**.

Under **Collections**, enter a username or paste a Wallhaven collection URL.
Public collections need no account. To browse your own private collections, use
**Account** to enter your username and API key. Keys are stored in the desktop
keyring; Ballpaper does not store your Wallhaven password. **Use account filters**
copies your browsing preferences into Search. Wallhaven applies account blacklists
to authenticated searches.

Choose **Link to bucket…** on a collection or saved search, or begin with
**Buckets → Link Wallhaven…**. This uses the existing bucket chooser and New bucket
editor. Select how many wallpapers to keep (120 by default); the daemon refreshes
the source hourly while Wallhaven is on. Bucket cards show cached counts, refresh status, **Refresh**,
**Edit filters…** and **Unlink**.

To start from **Automation**, choose **Add Wallhaven Source**, set your
filters and choose **Use in schedule**. Choose or create a bucket if prompted,
then set its interval and turn rotation on. A bucket rotates on displays using
that bucket; choose it in **Displays** or activate it in **Buckets**.

**Set wallpaper** and scheduled rotation use the app cache. They do not fill your
wallpaper folder. **Download**, **Favourite & keep**, or **Add to bucket…** saves a
permanent copy. You can also save the currently displayed wallpaper in **Displays**.
If the bucket has one linked folder, the copy goes directly there, with no extra
Wallhaven subfolder. Override this with **Buckets → Choose download folder…**.
For buckets without a folder, set **Wallhaven → Downloads → Choose folder…**;
the fallback is your library's `Wallhaven/` directory. If a bucket has several
folders, choose its download folder or set a global default.

Cached images work offline. Active source pools, current wallpapers, history and
explicitly referenced images are retained; unreferenced cache files expire after
seven days. Existing library downloads are left alone. Ballpaper favourites are
local; changing collections or favourites on Wallhaven still happens on its website.

## Stop wallpapers

```sh
ballpaperctl stop
```

This clears saved assignments but leaves the service available. Closing the picker
does not stop wallpapers. Terminating the daemon preserves its saved assignments,
which it restores next time it starts. Ballpaper does not change login autostart
configuration or terminate other wallpaper applications.

## Group wallpapers and rotate them

In **Buckets**, create a collection and use **Add files…** to select images in the
desktop's file chooser. To choose existing library images, use **Select from Library**.
Library's **Select** mode has visible checkboxes, Select all and Add to bucket controls.
The same wallpaper can be in several buckets. Activate a bucket to filter Library
and the layer picker. **All wallpapers** is always available.

Open **Automation** to set each bucket's timer and shuffle style. Enter hours,
minutes and seconds, and use **On** or **Off** to start or stop a timer. Open
**Workspaces** to assign a bucket or choose a fixed image for each Umbriel workspace. Assignments
follow workspace moves between displays. Use named workspaces, including globally
named numbers, for assignments that persist across compositor restarts.

![Automation showing the timer for All wallpapers and the swap transition settings](../website/assets/screenshots/automation.webp)

See the [complete bucket guide](../README.md#buckets-workspaces-and-automatic-rotation)
for workspace identity, commands and timer details.
