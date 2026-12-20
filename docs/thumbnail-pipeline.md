# Thumbnail pipeline

Local originals use the [freedesktop thumbnail cache](https://specifications.freedesktop.org/thumbnail/latest/), shared with Rummage and other desktop applications. Generated entries are ordinary lossless PNGs, not an application-specific container.

## Request and reuse

1. Select the tier from physical display coverage (including display scale and cover cropping): 128, 256, 512 or 1024 pixels on the longest edge.
2. Validate a desktop entry's file URI and modification time. Check file size and Ballpaper's nanosecond timestamp when those optional fields exist. Read the smallest available tier at least as large as requested, downscaling a larger cached entry as necessary.
3. On a miss, try a suitable legacy private thumbnail before decoding the source.
4. Decode at the requested tier. JPEG and WebP use decoder scaling; PNG currently requires a full decode followed by resizing.
5. Save an unedited, uncropped PNG atomically with private file permissions. Check that the source has not changed during generation. Apply private image adjustments only after obtaining these shared pixels.

The grid and card layouts initially request at most 256px. If their coverage needs a larger image, they retain the initial texture until refinement finishes. Small thumbnails are never upscaled and accepted as a completed larger request. The fullscreen Slices view may request up to 4096px for large or HiDPI coverage; images above the standard cache tiers are decoded on demand and are not written into the desktop cache.

Ordinary layouts load visible and nearby items. The globe retains its separate tiny atlas for its tiles and facet grouping. Provider previews, video posters and square crops continue to use Ballpaper's private WebP cache. Opening a cached PNG itself does not recursively cache another thumbnail of it.

## Warm-up and ownership

App Settings and the random-order background warmer prepare the shared **256px** tier. A build shares a **192 MiB new-write allowance** among its workers. Existing cache hits consume none of that allowance. Independent builds have independent allowances.

This is not a total-size cap on the desktop cache. Ballpaper does not scan the shared directory for quotas, lock the whole directory for each write, or evict another application's thumbnails. Shared cache cleanup remains separate. The old 192 MiB per-size pruning policy remains confined to private specialty previews.

## Reproduce the measurements

```sh
nix develop --command meson compile -C build thumbnail-cache-benchmark
nix develop --command build/thumbnail-cache-benchmark /path/to/wallpapers 5
```

The benchmark uses a fresh temporary cache/config for each run, then repeats the build against the populated cache. It never uses or clears the real desktop cache. JSON lines report time, created/failed counts and cache bytes. The OS file cache is not flushed. These are preparation/validation timings, not GPU rendering or end-to-end picker frame timings.

Local measurements on an Intel Core Ultra 9 275HX, optimized build, five runs for 54/390 entries and three runs for 1,000 entries, median:

| Collection | Empty thumbnail cache | Populated desktop cache | PNG cache bytes |
| --- | ---: | ---: | ---: |
| 54 local images (28 JPEG, 26 PNG) | 0.236 s | 0.007 s | 4,025,240 |
| 390 entries cycling through those 54 images | 0.951 s | 0.023 s | 29,215,932 |
| 1,000 entries cycling through those 54 images | 2.354 s | 0.053 s | 74,723,762 |

The larger collections repeat sources using different paths. They measure larger thumbnail workloads, not independent cold disk reads. The earlier 1024px private-cache builder measured 2.410 s before scaled JPEG decoding and 1.373 s afterwards on that collection. The new 256px pipeline deliberately prepares fewer pixels, so those figures compare user-visible preparation policies, not equal-resolution codec throughput.

## Validation

The desktop-cache regression test uses independently written PNGs, including text after IDAT and an undecodable original, to prove that a foreign cache hit bypasses source decoding. It covers URI escaping, source invalidation, corruption, larger-tier reuse, no upscale on a large request, legacy migration, transparency, private permissions, cache recursion, edits and write allowances. Decoder and layout tests cover JPEG variants and EXIF, physical sizing and HiDPI coverage. The complete Meson suite contains 33 tests.

The legacy `layer_views.py` script currently has unrelated assumptions about all cards being clipped to their band and a fixed keyboard row in the F2 settings editor. The existing curved-card overflow behavior contradicts the first assumption. Its rendering/navigation checks were exercised, but the complete legacy script is not counted as a passing check. The dedicated grid, carousel-motion and overflow checks validate the thumbnail paths separately.
