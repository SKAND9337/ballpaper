# Attribution and source provenance

Papers is based on the product and interaction design of **[skwd-wall by
liixini](https://github.com/liixini/skwd-wall)**. Its animated, image-led picker,
multiple layouts and integrated wallpaper/theming scope guide this project.
Reviewed reference: `v2`, revision `79fdbd6bc43084b38d4388280468c8f4d6f052cc`.
The initial Papers implementation is new C++ code: no skwd Rust source, shaders,
or bundled artwork has been copied. Retain upstream MIT notices and record the
original paths here when adapting actual code or assets. See the reference's
[licensing notes](https://github.com/liixini/skwd-wall/blob/79fdbd6bc43084b38d4388280468c8f4d6f052cc/LICENSING.md)
before reusing third-party resources.

## Native UI library

`vendor/noctalia-ui/` is a pinned copy of `lib/` from
[Noctalia](https://github.com/barrulus/noctalia), revision
`b988129e8af4fb0739aa468c9190952930ae97c9`.
Copyright (c) 2026 Noctalia Authors, MIT; see the adjacent `LICENSE`.
The library is compiled into Papers; no installed Noctalia shell, sibling source
tree, service, configuration or IPC is used. The optional codec pack is disabled.
The source is retained without modifications; Papers supplies its own decoder,
layer-shell implementation, identity, asset installation and event loop.

Bundled library assets include the Tabler icon font, with its own notice in
`assets/fonts/tabler-icons-license.txt`. The optional, currently uncompiled
Wuffs source retains its MIT and Apache-2.0 licence files in `third_party/wuffs/`.
Generated protocol code retains the notices in the protocol XML inputs.

## Glass controls

`src/glass.h` adapts the tinted body, reflection and rim treatment from
`src/app/controls.hpp` in [NoTaker](https://github.com/barrulus/notaker), local
revision `2b9124161c8caaddb2dde8344bdc9745dba448a7`.
Copyright (c) 2026 barrulus, MIT; the full notice is in `data/notaker-LICENSE`
and installed with Papers. Papers uses its own native scene nodes; no NoTaker
runtime or Rummage library is needed. Background-only opacity follows the same
interaction design, retaining opaque foreground content and compositor-owned blur.

## Layer-shell protocol

`data/wlr-layer-shell-unstable-v1.xml` was copied from the local Umbriel
`protocols/` tree. It is the wlr layer-shell protocol, version 5, with copyright
and permissive notice retained in its header. The argument named `namespace`
was renamed to `namespace_` for C++ generated-header compatibility. Papers binds
up to version 4; it does not use Umbriel compositor code.

`tests/wlr-virtual-pointer-unstable-v1.xml` also comes from the local Umbriel
protocols tree, with its original permissive notice intact. It is used only by
the isolated input test driver, which is not installed with Papers.

## System libraries and optional helpers

Wayland, EGL/GLES, Cairo, Pango, FreeType, HarfBuzz, Fontconfig, GLib/GIO,
xkbcommon, stb, libwebp and nlohmann/json retain their respective upstream
licences. Neither Qt nor the GTK widget toolkit is a Papers dependency.
**[Hellwal by danihek](https://github.com/danihek/hellwal)** (MIT) is the external
C colour-generation/template helper. It is packaged as a separate executable;
its source is not copied or linked into Papers. It replaces Matugen in the
default runtime dependencies.

Video playback uses **[mpvpaper by GhostNaN](https://github.com/GhostNaN/mpvpaper)**
(GPL-3.0), distributed as a separate executable and controlled over mpv's JSON
IPC. FFmpeg supplies video thumbnails. Neither helper's source is copied or
linked into Papers. Nix pins their package versions through `flake.lock`.
Wallhaven API results and downloaded artwork have their own authors and rights;
source URLs are retained beside downloads. libcurl supplies HTTPS transport.
