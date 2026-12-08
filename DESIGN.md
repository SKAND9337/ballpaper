# Ballpaper: a native application based on skwd-wall

## Product and constraints

Ballpaper takes [skwd-wall](https://github.com/liixini/skwd-wall) as its product,
interaction, and feature reference: an attractive wallpaper browser and engine
with images, video, Wallpaper Engine scenes, transitions, online discovery, and
wallpaper-driven desktop theming. The picker and theme editor are central to the
application. A static wallpaper client alone does not satisfy this project.

Confirmed direction, 2026-12-08:

- Run independently inside existing **Umbriel, Niri, and Hyprland** sessions.
- No compositor modifications, replacement session, or running Noctalia shell.
- Implement Ballpaper in C++; avoid Qt and GTK.
- Do not base the application or rendering services on Rust. **Hellwal (C) is the preferred colour helper**, replacing Matugen.
  Matugen was permitted earlier but is no longer a default dependency.
- Reuse and adapt suitable skwd code, algorithms, shaders, and assets with
  attribution and their applicable notices. Preserve the distinctive experience.
- Prioritise a deployable application, with explicit stages towards the broader
  reference feature set. KDE is deferred.

Status: a standalone native preview now builds in this repository. It includes
Seven shader picker layouts (Slices, Depth, Wall, Hex, Sandy, Hand and Collection),
a configurable wallpaper-only layer with a centred carousel,
local images and videos, independent background services,
per-output controls and restoration, image crossfades, Wallhaven search/download,
and a 16-slot Hellwal editor with saved light/dark overrides. It has passed
isolated package and automated Wayland tests. This remains a preview; scene
support, the broader layout/effect catalogue and the other parity targets below
are unfinished. See README.md and docs/SCENES.md for the tested scope.
The earlier prototype in `../bumbriel` implements only static wallpapers inside
Umbriel. Neither that prototype nor the earlier static-client design represents
completion of this product.

## What the reference actually contains

Source inspection used skwd-wall's `v2` branch at
[`79fdbd6bc43084b38d4388280468c8f4d6f052cc`](https://github.com/liixini/skwd-wall/tree/79fdbd6bc43084b38d4388280468c8f4d6f052cc).
This is a reference snapshot, not a promise to chase every future upstream change.

The suite spans multiple repositories:

| Upstream component | Observed role | Implication for Ballpaper |
| --- | --- | --- |
| `skwd-wall` | Rust/Iced/wgpu graphical frontend, picker, editors and daemon client | Recreate/adapt its interactions in native C++; wrapping this binary would retain Rust |
| `skwd-deck` | Rust service, configuration, library, rules, palette and control crates | Implement the needed orchestration in Ballpaper; preserve useful behaviour and data concepts |
| `skwd-paper` | Rust wallpaper rendering/runtime, image, video, audio, scene and shader components | Reuse suitable shader resources; use native playback engines initially instead of porting the whole runtime |
| `skwd-lens` integration | Separate semantic-search helper and model protocol | Keep local visual search on the roadmap; choose a non-Rust implementation for Ballpaper |

The frontend's [Cargo manifest](https://github.com/liixini/skwd-wall/blob/79fdbd6bc43084b38d4388280468c8f4d6f052cc/Cargo.toml)
contains sibling-path dependencies on all three companion projects. Its
[IPC client](https://github.com/liixini/skwd-wall/blob/79fdbd6bc43084b38d4388280468c8f4d6f052cc/src/infrastructure/ipc/client.rs)
connects to a resident service. Porting the frontend alone would not remove the
Rust runtime dependencies.

The inspected companion revisions are `skwd-deck`
`2f7ea97a6e3a9c3802696fa94313740da16c5303` and `skwd-paper`
`ab6d71d6abaeb0f519003c11ff968c9dc296ed11`. These were inspected independently;
no claim of a tested build of this combination is made.

## Feature scope retained from skwd

These are product requirements and staged parity targets. Their placement in a
later milestone is sequencing, not removal from scope.

| Area | Ballpaper target | First deployment / subsequent work |
| --- | --- | --- |
| Visual picker | Animated image-led browsing, previews, keyboard navigation and multiple layouts | Implemented: Slices, Depth, Wall, Hex, Sandy, Hand and Collection; extend metadata and richer media previews |
| Local library | Background indexing, cached thumbnails, search, tags, favourites and filters by media, shape, resolution, folder and colour | Core library first; richer metadata and semantic search follow |
| Images | PNG/JPEG/WebP initially; cover, contain, stretch, centre, tile and span | Core modes first; tile/span and extra codecs follow |
| Video | Looping playback, previews, per-output pause, mute and volume | Native helper first; integrated/shared rendering later |
| Wallpaper Engine | Local Workshop discovery, supported scene/video projects, previews and editable scene properties | Evaluate native scene playback immediately; expose only verified capabilities and expand the supported corpus |
| Transitions | GPU effects, previews, configurable duration and saved choices | Crossfade plus a small adapted skwd selection first; expand to skwd's classic, sand and studio families |
| Image effects | Stackable adjustments/filters, preview and save a derived wallpaper | Add after the initial selection/apply flow; retain originals |
| Display control | Independent content, fit, audio and saved assignments for each monitor | Include per-output assignments from the start; add display locks, spanning and richer audio policy |
| Colour theming | Hellwal generation, light/dark variants, individual colour editing, saved palettes and wallpaper profiles | Basic generation and saved overrides first; full role editor and application-template controls follow |
| Online sources | In-app Wallhaven and Steam Workshop search, previews, download/import and apply | Wallhaven first; local Steam library immediately, remote Workshop/download integration next |
| Playlists | Curated and filter-based lists, shuffle/sequential order, dwell time and per-output assignment | Simple rotation first; full playlist management next |
| Scheduling | Time/date, sunrise/sunset, weather, power/battery and display conditions, composable rules | Time-based changes first; richer conditions and rule editor follow |
| Desktop integration | Workspace assignments and Niri overview/backdrop options | Optional compositor adapters after baseline wallpaper operation |
| Automation | CLI, history, events/hooks and portable appearance profiles | Core apply/status/control first; richer scripting and export follow |
| Efficiency | No idle picker animation; bounded caches; sensible video pause and power policies | Measure from the first deployment; decoder/device sharing is a later optimisation |

The broader reference also includes additional online providers such as YouTube
and Bing Daily, local semantic search, localisation/RTL support, and advanced
audio arbitration. Keep these tracked as later parity work. Do not describe the
first release as complete skwd parity or inherit upstream performance claims.

Reference detail lives in the pinned
[picker modes](https://github.com/liixini/skwd-wall/blob/79fdbd6bc43084b38d4388280468c8f4d6f052cc/src/contracts/picker/mode.rs),
[frontend modules](https://github.com/liixini/skwd-wall/tree/79fdbd6bc43084b38d4388280468c8f4d6f052cc/src/frontend),
[theme roles](https://github.com/liixini/skwd-wall/blob/79fdbd6bc43084b38d4388280468c8f4d6f052cc/src/frontend/theme/roles.rs),
and [playlist contracts](https://github.com/liixini/skwd-wall/blob/79fdbd6bc43084b38d4388280468c8f4d6f052cc/src/contracts/playlists.rs).
The source has more picker variants than the README's introductory four-mode
summary; use the inspected source when making a detailed parity checklist.

## Recommended fastest implementation path

Use **C++23, Meson, direct Wayland, EGL/OpenGL ES, and an existing native UI
foundation**. Adapt the product in vertical slices instead of translating the
entire Rust suite before delivering anything.

The local Noctalia tree already provides a reusable starting point:

- `../noctalia/lib/meson.build` declares a self-contained `noctalia-ui` library,
  explicitly isolated from `src/`, with its own system dependencies.
- It includes Wayland connection/output handling, ordinary application windows,
  fractional scaling, rendering, text, controls and virtualised lists/grids.
- Its declared core uses EGL/GLES, Cairo/Pango, FreeType/HarfBuzz, GLib/GIO and
  Wayland. These dependencies do not require the GTK widget toolkit or Qt.
- Layer-shell support is outside that library in
  `src/shell/wayland/layer_shell.*` and `layer_surface.*`; adapt that small boundary
  separately rather than pulling in the shell application.

**Recommendation:** vendor a pinned, attributed copy of the reusable library
inside Ballpaper, with Ballpaper-owned build files, assets, application identity and
state directories. The inspected Noctalia HEAD is
`b988129e8af4fb0739aa468c9190952930ae97c9`. The pinned library is now vendored,
and Ballpaper has passed an isolated Nix package build without any sibling source
trees. Its picker and wallpaper service have been exercised in isolated Wayland
sessions. See README.md for the tested scope and remaining limitations.

This preserves independent deployment: Noctalia need not be installed, running,
or present beside Ballpaper at build time. Do not link its shell core or depend on
its configuration, services or IPC. Shared source ancestry is acceptable; shell
ownership of Ballpaper is not.

Keep the optional codec pack disabled initially: it brings in librsvg and extra
formats unnecessarily. Add the required raster decoders directly. Do not use
reuse as a reason to inherit the entire shell's dependency graph.

For playback, start with process adapters to existing native tools:

| Need | Initial implementation | Later refinement |
| --- | --- | --- |
| Picker and static wallpaper | Adapt the native UI/rendering foundation; own background surfaces | Port more skwd layout/effect algorithms and shaders |
| Video wallpaper | Supervise `mpvpaper` and control its mpv IPC | Integrate `libmpv` if needed for consistent transitions, shared presentation and lower overhead |
| Wallpaper Engine scenes | Evaluate `linux-wallpaperengine` as a separate native renderer | Extend adapter capabilities or selectively port scene functionality after measuring compatibility |
| Wallpaper-derived themes | Invoke Hellwal; persist Ballpaper-owned palette profiles and edits | More template integrations and editing tools |
| Library and downloads | C++ workers, SQLite, libcurl and native image/thumbnail code | Semantic indexing and more providers |

[mpvpaper](https://github.com/GhostNaN/mpvpaper) supplies native video wallpaper
playback. [linux-wallpaperengine](https://github.com/Almamu/linux-wallpaperengine)
is a C++ scene-rendering candidate with Wayland support and documented limits;
it needs the user's Wallpaper Engine assets. Neither has been validated here on
all three target compositors. Test representative content before making support
claims, including scene property controls and audio.

Using external renderers gets playback working sooner but does not reproduce
skwd's shared decoder architecture or arbitrary transitions between all media
types. Advertise capabilities per backend. Do not promise seamless scene/video
transitions while different processes own their surfaces.

## Application architecture

```text
ballpaper: visual picker, previews, theme editor, online browsers
ballpaperctl: scripting and keybindings
                  |
          versioned local IPC
                  |
ballpaperd: library, profiles, display assignments, playlists, rules
       |                   |                      |
       v                   v                      v
native image renderer   native media helpers   Hellwal / downloads
       |                   |
       +---- Wayland background surfaces ----+
                            |
                 Umbriel / Niri / Hyprland
```

Names are proposed interface names, not commands that exist today. The picker
can exit while wallpapers, schedules and saved assignments remain active.
Download and thumbnail work stays off the UI thread. A failed media load retains
the previous working assignment.

The service maintains one authoritative assignment per output. Changing backend
must retire the old renderer deliberately; do not depend on unspecified ordering
between multiple background surfaces. Track only processes Ballpaper started.
Native images can transition in one surface; external-renderer handoffs initially
use a documented cut/fallback rather than an unverified crossfade.

Keep public control separate from compositor-specific logic. Ordinary wallpaper
operation uses Wayland protocols. Workspace and overview features use optional
adapters for each compositor and do not prevent the application from working
when those integrations are unavailable.

## Picker and theming behaviour

The initial UI must already feel like a wallpaper application: large imagery,
smooth selection/hover behaviour, responsive search, clear output targeting,
media badges, preview, and visible apply state. Include skwd-inspired Slices and
grid layouts in the first usable release. Avoid spending the first release on a
new widget toolkit when the existing native controls can supply the basics.

Render only while content changes or animations are active. Load thumbnails
asynchronously, virtualise large collections, and release preview resources when
the picker closes. Expose keyboard access to selection, search and apply.

The colour workflow is:

1. Choose a wallpaper and a theme mode/seed.
2. Ask Hellwal to generate a palette.
3. Merge saved per-wallpaper and per-role overrides into the effective palette.
4. Preview that effective palette in the editor and configured application views.
5. Apply/export templates using those same effective values, then persist the
   profile for subsequent wallpaper selections.

The reference exposes 50 Material roles; the requested Hellwal backend instead
uses 16 palette slots, with separate light/dark variants and editable values.
Support named presets and resetting individual edits. Keep template handling
behind an adapter and verify overrides reach generated files exactly. Hellwal's
additional comfort-mode special variables are not yet editable/exported. Missing
Hellwal disables generation cleanly while browsing and wallpaper playback continue.
Old Matugen palettes remain readable; users must regenerate before Hellwal export.

## Wayland and persistence requirements

Own one background layer surface per assigned output for the native renderer,
with all-edge anchoring, no keyboard interaction, an empty input region, and an
exclusive zone of `-1`. Follow configure/acknowledgement and buffer ownership
rules. Handle unplug/replug, portrait outputs and fractional scaling. The
[upstream layer-shell specification](https://raw.githubusercontent.com/swaywm/wlr-protocols/master/unstable/wlr-layer-shell-unstable-v1.xml)
is the protocol contract, not Umbriel's internal scene graph.

Configuration, persistent selections and caches use Ballpaper-owned XDG locations.
IPC is scoped to the current Wayland session under `$XDG_RUNTIME_DIR`. Use output
names and metadata for assignments, not ephemeral registry IDs. Startup uses the
existing session environment; it never takes DRM ownership or starts a compositor.

Document how to turn off another wallpaper provider, including Noctalia's
wallpaper feature, while retaining its panels. Do not silently terminate other
providers. Basic rendering must work with Noctalia absent on all three targets.

## Deployment stages and acceptance

1. **Prove the native foundation and media adapters.** Build the vendored UI in
   isolation, open an ordinary picker window, and display a wallpaper through
   layer-shell. Test native video and representative Wallpaper Engine scenes
   early to expose compatibility limits. This is an engineering checkpoint,
   not the delivered application.
2. **First useful deployment.** Ship the visual picker, local library, Slices/grid,
   image and video application, per-output selection, saved state, basic
   transitions, Wallhaven browsing, Hellwal generation and saved colour overrides.
   Include local Workshop discovery and verified scene playback where supported;
   show a clear unsupported state otherwise. Package with a desktop entry and
   optional user-service/session autostart. Nix packaging is the initial local
   deployment route, with a conventional Meson install retained.
3. **Complete the main skwd workflows.** Expand the theme designer, Steam browsing
   and downloads, scene controls, transition/effect catalogue, audio mixer,
   playlists, schedules and monitor locks. Ensure the CLI and UI share behaviour.
4. **Extend parity and optimise.** Extend media previews and metadata, richer rules,
   semantic search, additional providers, workspace/overview adapters and
   portable profiles. Optimise shared media resources using actual measurements.

Before calling a deployment ready, run the same package inside Umbriel, Niri and
Hyprland without Noctalia. Cover two monitors, mixed scales, portrait orientation,
hotplug, restore after restart, UI close/reopen, failed decodes/downloads, helper
failure, missing Hellwal, and persistence of colour edits. Measure startup, idle
CPU, memory and frame behaviour; do not substitute upstream benchmarks for tests.

The first deployment is intentionally smaller than full parity, but it must
include browsing, playback and theming together. Do not recast online discovery,
scene support or the theme editor as unrelated future products.

## Attribution and reuse

Credit skwd-wall and liixini prominently in the README and About view, link the
upstream projects, and record the revision and original path of adapted files.
Retain MIT notices for translated code and reused resources. Review individual
shader/font/icon notices rather than assuming every dependency has the root
project's licence. The upstream
[licensing notes](https://github.com/liixini/skwd-wall/blob/79fdbd6bc43084b38d4388280468c8f4d6f052cc/LICENSING.md)
explicitly distinguish original code from third-party assets.

Do the same for the native UI source extracted from Noctalia. The original Ballpaper
code may use MIT; separately packaged playback helpers retain their own licences.
The native UI library has been imported with its notices. See THIRD_PARTY.md
for exact provenance. No skwd source or assets have been copied yet.

## Existing prototype disposition

`../bumbriel` commits `9a4dd030` and `60e18c02` remain a static-image experiment.
Its `wlr_scene_*` rendering, `Server`/`Output` ownership, compositor configuration
and TTY launcher cannot become Ballpaper' application architecture. Image-fit maths
may inform the native renderer, but the broader skwd-based product drives the
implementation. Do not modify or revert that sibling repository as part of this
replanning work.
