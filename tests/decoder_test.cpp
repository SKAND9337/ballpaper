#include "decoder.h"
#include "image_adjustments.h"
#include <cairo.h>
#include <webp/encode.h>
#include <iostream>
#include <fstream>
#include <filesystem>
#include <unistd.h>

void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
int main() {
  ballpaper::RasterDecoder decoder;
  try {
    char cache[]="/tmp/ballpaper-thumbnails-test-XXXXXX";check(mkdtemp(cache),"Cannot create cache fixture");
    setenv("XDG_CACHE_HOME",cache,1);
    setenv("XDG_CONFIG_HOME",cache,1);
    std::vector<std::uint8_t> png;
    auto* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 12, 8);
    auto* context = cairo_create(surface); cairo_set_source_rgb(context, 0.8, 0.2, 0.4); cairo_paint(context);
    cairo_surface_write_to_png_stream(surface, [](void* closure, const unsigned char* data, unsigned length) {
      auto& bytes = *static_cast<std::vector<std::uint8_t>*>(closure);
      bytes.insert(bytes.end(), data, data + length); return CAIRO_STATUS_SUCCESS;
    }, &png);
    cairo_destroy(context); cairo_surface_destroy(surface);
    const auto decoded = decoder.decode(png.data(), png.size(), 1000);
    check(decoded && decoded->width == 12 && decoded->height == 8 && decoded->pixels.size() == 384, "PNG decoding failed");
    check(!decoder.decode(png.data(), png.size(), 20), "Declared pixel limit ignored");
    check(!decoder.decode(png.data(), 18, 1000), "Truncated PNG accepted");
    check(!decoder.decode(nullptr, 0, 1000), "Empty input accepted");
    std::uint8_t* webp = nullptr;
    const auto length = WebPEncodeLosslessRGBA(decoded->pixels.data(), 12, 8, 48, &webp);
    const auto image = decoder.decode(webp, length, 1000); WebPFree(webp);
    check(image && image->pixels == decoded->pixels, "Lossless WebP pixels changed");
    char path[] = "/tmp/ballpaper-image-XXXXXX"; const int fd = mkstemp(path); check(fd >= 0, "Cannot create fixture"); close(fd);
    { std::ofstream file(path, std::ios::binary); file.write(reinterpret_cast<const char*>(png.data()), png.size()); }
    const auto small = decoder.loadFile(path, 4, false);
    const auto square = decoder.loadFile(path, 4, true);
    check(small && small->width == 4 && small->height == 3 && small->sourceWidth == 12, "Thumbnail bounds or source dimensions lost");
    check(square && square->width == 4 && square->height == 4, "Square crop failed");
    auto warm=decoder.loadFile(path,4,false);
    check(warm && warm->rgba==small->rgba && warm->sourceWidth==12,"Cached thumbnail changed pixels or dimensions");
    for(const auto& entry:std::filesystem::directory_iterator(std::filesystem::path(cache)/"ballpaper/thumbnails"))
      std::ofstream(entry.path())<<"damaged cache";
    warm=decoder.loadFile(path,4,false);check(warm && warm->rgba==small->rgba,"Damaged thumbnail did not regenerate");
    ballpaper::saveImageAdjustments(path,{120});
    auto adjusted=decoder.loadFile(path,4,false);
    auto expected=small->rgba;ballpaper::adjustImagePixels(expected,{120});
    check(adjusted && adjusted->rgba==expected,"Warm thumbnail ignored saved adjustment");
    const auto preview=decoder.loadFile(ballpaper::imageAdjustmentPreview(path,{}),4,false);
    check(preview && preview->rgba==small->rgba,"Original comparison used saved edits");
    const auto draft=decoder.loadFile(ballpaper::imageAdjustmentPreview(path,{-120}),4,false);
    expected=small->rgba;ballpaper::adjustImagePixels(expected,{-120});
    check(draft && draft->rgba==expected,"Draft preview used saved settings");
    check(ballpaper::loadImageAdjustments(path).hue==120,"Preview saved a draft");
    ballpaper::saveImageAdjustments(path,{});
    warm=decoder.loadFile(path,4,false);check(warm && warm->rgba==small->rgba,"Cache compounded edits or reset failed");
    {std::ofstream file(path);file<<"corrupt replacement image";}
    check(!decoder.loadFile(path,4,false),"Changed source reused a stale thumbnail");
    unlink(path);std::filesystem::remove_all(cache);
    std::cout << "raster decoder checks passed\n"; return 0;
  } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
