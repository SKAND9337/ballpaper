# skwd-wall parity branch

Reference: [skwd-wall](https://github.com/liixini/skwd-wall), v2 commit
`79fdbd6bc43084b38d4388280468c8f4d6f052cc` (inspected 2026-12-12).
Ballpaper baseline: `d65567e`. Branch: `feat/skwd-wall-parity`.

This is a feature and review ledger, not a claim of complete parity. Upstream's
README, library filters, schedule conditions, playlist contracts, frontend pages
and infrastructure modules were inspected. Its v2 frontend depends on separate
skwd-deck, skwd-lens and skwd-paper engines; those engines are not bundled here.

## Implemented in this branch

| Capability | Implementation and entry point |
| --- | --- |
| Library annotations | Favourites, hidden files, tags and notes under **Library → Details**, with F/H shortcuts |
| Library filters | Media type, shape, folder, resolution, file size, duration, average colour, tags, favourites and text; native controls for the common filters, all filters through TOML/CLI |
| Metadata | Lazy ffprobe dimensions/duration and ffmpeg average colour; disk cache invalidated by source size and modification time |
| Smart/manual buckets | Saved filters, source-less smart buckets, explicit file order, per-display bucket assignment; background scans keep the daemon responsive |
| History and display locks | Persisted 64-entry history per display, previous/forward, missing-file skipping and rotation locks under **Displays → Display Controls** |
| Conditional schedules | First matching rule per display; nested All/Any/Not; time, date, weekdays, year, sunrise/sunset, weather, power, battery and connected-display predicates; native rule editor and TOML/CLI |
| Location and weather | Explicit coordinates in the rule page or CLI; Open-Meteo weather cache refreshed while weather rules exist; no inferred location |
| Bing Daily | Eight recent images by market, thumbnails, UHD download and attribution under **Library → Bing Daily** |
| YouTube | Search/URL discovery, thumbnails, bounded download and attribution under **Library → YouTube**, with yt-dlp bundled in Nix |
| Image-effect stacks | Ordered grayscale, sepia, invert, warm, cool, posterize, vignette and blur, after existing H/S/B/C controls, under **Library → Edit image** |
| PNG export | Full-resolution edited PNG, preserved original and alpha, refusal to overwrite an existing destination; UI and CLI |
| Saved palettes | Named palettes and per-wallpaper profiles under **Theme colours → Palette**. Theme following uses these profiles. |
| Native video | Video plus GIF/APNG animation through in-process FFmpeg decoding, one decoder and shared YUV GPU textures per source, shared VAAPI/CUDA devices with software fallback, bounded audio, looping and independent per-display pause; no mpvpaper |
| Playback policies | One audible player for duplicate videos, automatic battery pause/mute/threshold; **Displays** and CLI; manual intent survives automatic policy changes |
| Event hooks | Wallpaper-success/stop events with literal argument substitution, child-process limits and timeouts; `hooks.toml` |
| Look packs | Validated portable appearance/layout/transition/palette settings, preflight check, import backup and rollback in **App Settings** and the CLI |
| Workspace providers | Niri event stream and Hyprland event-triggered snapshots, in addition to Umbriel; stable workspace identities and reconnect behaviour |

Existing image/video playback, eight layouts, transition imports, Wallhaven,
linked folders, shared scheduling, random intervals, Hellwal and Noctalia remain
in place. Video now uses Ballpaper's own background surfaces and shared GLES renderer.

## Review walkthrough

1. Open **Library** and choose **Local**, **Wallhaven**, **Bing Daily** or **YouTube**.
   Use **Details** to favourite or tag a wallpaper. Use **Filters** to narrow the
   local gallery by shape or resolution, show hidden wallpapers, or save a bucket filter.
2. Open **Displays → Display Controls**. Assign different buckets, lock one
   display, manually apply another wallpaper, then navigate its history. Locks
   block new automatic changes. A change already loading can finish.
3. Open **Automation → Rules**, choose **New rule**, and set when it applies, what it
   shows and on which displays. **Add group** nests All/Any conditions, and **is not** or
   **Invert** negates them. Rules
   evaluate top to bottom. A missing sensor, polar sunrise or stale weather is
   unknown, including under Not, so it does not accidentally activate a rule.
4. Open **Image adjustments** on an image, add effects, reorder them, and export.
   The export uses the current draft; Save retains the adjustments for playback.
5. Save a named palette or choose **Save for image**. With theme following and a
   target enabled, that image's profile is restored on later wallpaper changes.
6. Export a saved look under **App Settings**, change the appearance, then import
   the pack. The status gives the directory containing the previous settings.

## CLI examples

Commands use the existing `ballpaperctl`; run `ballpaperd` for display actions.
Use actual absolute paths and connector names from `ballpaperctl outputs`.

```sh
ballpaperctl library favorite /path/forest.jpg on
ballpaperctl library tags /path/forest.jpg nature green
ballpaperctl library notes /path/forest.jpg 'Evening wallpaper'
ballpaperctl library info /path/forest.jpg
ballpaperctl library list /path/wallpapers filter.toml
ballpaperctl buckets create Nature
ballpaperctl buckets filter Nature filter.toml
ballpaperctl buckets rotation Nature 300 manual
ballpaperctl buckets assign-output Nature DP-1
ballpaperctl lock DP-1
ballpaperctl history previous DP-1
ballpaperctl history next DP-1
ballpaperctl unlock DP-1
ballpaperctl schedule import rules.toml
ballpaperctl schedule location 51.5 -0.12
ballpaperctl online weather
ballpaperctl online bing en-GB
ballpaperctl online youtube 'forest waterfall'
ballpaperctl image effects /path/forest.jpg adjustments.toml
ballpaperctl image export /path/forest.jpg /path/forest-edited.png
ballpaperctl palettes save 'Forest evening'
ballpaperctl palettes bind /path/forest.jpg
ballpaperctl playback-policy set pause_below_percent 20
ballpaperctl look-pack export forest-look.toml
ballpaperctl look-pack check forest-look.toml
ballpaperctl look-pack import forest-look.toml
```

`online` search returns a JSON array. Save one result object to a file and pass it
to `ballpaperctl online download ITEM.json` to download through the CLI.
`buckets reorder BUCKET FILE...` requires every explicit member exactly once and
sets manual order. Linked-folder entries follow explicit members. A named bucket
with a filter and no linked folders/files searches the whole configured library.
Workspace assignments override per-display buckets; shared scheduling uses the
active bucket; matching conditional rules take priority over both.

Example `filter.toml` (bounds can be omitted):

```toml
type = "image"
orientation = "landscape"
favorites = true
tags = ["nature"]
tags_any = false
min_width = 1920
min_height = 1080
sort = "newest"
# colour = "#43764a"
# colour_distance = 100
```

Other numeric bounds are `max_width`, `max_height`, `min_bytes`, `max_bytes`,
`min_duration` and `max_duration` (seconds). Colour distance is Euclidean RGB,
0–442; this is an average-colour filter, not semantic visual search.

Example `rules.toml`:

```toml
version = 1
enabled = true

[location]
latitude = 51.5
longitude = -0.12

[[rules]]
id = "Workday nature"
enabled = true
bucket = "Nature"
outputs = ["DP-1"]
interval_seconds = 600
when = { all = [{ weekdays = [1, 2, 3, 4, 5] }, { time = ["sunrise+30", "18:00"] }, { power = "external" }] }
```

A rule has exactly one `bucket` or absolute `path`. Omitted `outputs` means all
connected displays. `interval_seconds = 0` applies on rule entry. Omitted interval
uses the bucket's minimum interval (or zero for a fixed image). Conditional rules
do not yet use the bucket's random interval range. An explicit manual change is
kept until the next scheduled interval or rule change. Time windows include the
start and exclude the end; equal endpoints mean all day. Dates are inclusive,
using `YYYY-MM-DD` or annual `MM-DD`. Annual ranges and clock windows can wrap.

Example `adjustments.toml`:

```toml
hue = 0
saturation = 100
brightness = 100
contrast = 100
[[effects]]
kind = "sepia"
amount = 35
[[effects]]
kind = "vignette"
amount = 25
```

Example `~/.config/ballpaper/hooks.toml`:

```toml
version = 1
[[hooks]]
event = "wallpaper"
argv = ["/absolute/path/to/your-hook", "{output}", "{path}", "{mode}", "{event}"]
```

Hooks run only after successful changes, not startup restoration or failed loads.
`stop` is the other event. Placeholders occupy whole arguments, and no shell is
implicitly invoked. At most eight hook processes run concurrently, each with a
15-second timeout. Hook errors appear in daemon status. Look packs exclude hooks,
credentials, source paths, schedules, theme targets and external executables;
custom GLSL effects must be imported separately. Imports create
`~/.config/ballpaper/look-backup-*` before replacing preferences.

## Validation and limits

New unit suites cover library/filter/history semantics, schedule boundaries and
unknown sensors, provider parsing, ordered image effects, palettes, playback
policy, look-pack validation/backup, and workspace protocol framing. Integration
coverage uses disposable Sway sessions with private config/state/cache directories.
No tests change the running user's wallpaper or configuration.

The new two-display integration scenario covers successful/failed history,
locks and restart, smart display buckets, rule priority, literal hooks, PNG export,
native rule edits, duplicate-video audio transfer and compact layout. Validation
completed with all 23 Meson unit suites passing, plus these six integration scripts:
`parity_integration.py`, `integration.py`, `shared_schedule.py`,
`image_adjustments_ui.py`, `bucket_folders.py` and `workspace_opt_in.py`. The
workspace test uses Pixman because this host cannot initialise headless Sway EGL.
App rendering still runs through software GLES.

The native playback revision adds `native_video.py`: two outputs share one source
(including a symlink alias), loop, pause independently and stop decoding when both
are paused. A private PulseAudio null sink verifies actual volume/mute samples and
stream teardown. `library_sources_ui.py` exercises source selection, a fixture
YouTube search/download/apply, errors and cancellation; `wallhaven_ui.py` covers
saved searches and collections after the navigation change.

Online parser tests use fixtures. A live Bing smoke test returned eight results
and downloaded/decoded a 3840×2160 UHD image in a disposable directory. A live
YouTube search returned 22 videos, and a separate live URL download produced a
474,561-byte MKV. The UI download/apply test uses a local helper fixture.
YouTube uses `yt-dlp` and FFmpeg tools, bundled in the Nix package and development
shell; other packages declare these dependencies. network availability, account restrictions and upstream
API changes can still make individual requests fail. Niri and Hyprland providers
have protocol fixtures, including legacy negative IDs and newer Hyprland workspace
addresses; real compositor sessions still need manual review. The baseline
Umbriel workspace integration remains covered separately.

## Remaining upstream gaps

| Area | Work still required |
| --- | --- |
| Steam Workshop | Search/authentication backend, SteamCMD/client downloads and workshop library management |
| Wallpaper Engine | Scene loading/rendering, editable project properties, shaders/assets and scene audio |
| Semantic search | Local model/runtime, embedding index, background indexing and ranked query UI |
| Theme generators | Iris/Matugen/Wallust/Pywal/Caelestia/DMS/end-4 adapters and app templates; full 50-role Material editor |
| Rendering and power | Vulkan/zero-copy video interop, idle/occlusion playback policy and native scene pipeline |
| Desktop integration | KDE/KWin workspace and wallpaper/backdrop paths; Niri backdrop playback |
| UI parity | Configurable keyboard mappings, localization/RTL, remaining upstream picker/presentation controls and transition catalogue differences |
| Rich metadata | Weather annotations/filtering, broader source metadata editing and upstream-specific metadata fields |
| Packs and editing | Custom-effect assets/full theme packs, additional upstream image filters, richer palette naming/profile management and mouse-based playlist reordering |

Video frames are decoded once per source and uploaded once for all playing
outputs. Paused displays retain their own frame; pausing every consumer stops
decoding. Hardware frames currently pass through CPU YUV buffers before upload:
this is not zero-copy interop. Tests passed on both llvmpipe and a private Sway
session using Intel ARL GLES. In two-second 1080p/30fps samples, daemon CPU was
7.5% of one core for MPEG-4 software decoding on one or two outputs; H.264 VAAPI
used 22.5%/23.5%, with roughly 183 MiB RSS. Both-paused CPU was 0%. These are
short workload-specific samples, not a benchmark against mpvpaper. Hardware
readback remains an optimization target. VAAPI is tried before CUDA to favour
integrated decoding on hybrid systems. CUDA playback was also exercised before
that preference change. HDR tone mapping and orientation metadata remain unsupported. Wallpaper Engine scenes remain a separate unimplemented renderer.
