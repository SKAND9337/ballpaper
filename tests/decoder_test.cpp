#include "decoder.h"
#include "image_adjustments.h"
#include <cairo.h>
#include <webp/encode.h>
#include <iostream>
#include <fstream>
#include <filesystem>
#include <unistd.h>
#include <array>
#include <cstring>
#include <random>
// Static copies: the reference decoder for comparisons, without clashing with the library's stb.
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include <stb/stb_image.h>
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb/stb_image_write.h>

void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
std::vector<std::uint8_t> encoded(bool jpeg) {
  // Noise, so codec differences (such as JPEG IDCT rounding) show up in the pixels.
  constexpr int width=64,height=48;std::vector<std::uint8_t> rgb(width*height*3);std::mt19937 random(7);
  for(auto& value:rgb)value=static_cast<std::uint8_t>(random());
  std::vector<std::uint8_t> bytes;
  const auto write=[](void* context,void* data,int size){auto& out=*static_cast<std::vector<std::uint8_t>*>(context);out.insert(out.end(),static_cast<std::uint8_t*>(data),static_cast<std::uint8_t*>(data)+size);};
  if(jpeg)stbi_write_jpg_to_func(write,&bytes,width,height,3,rgb.data(),90);
  else stbi_write_png_to_func(write,&bytes,width,height,3,rgb.data(),width*3);
  return bytes;
}
// The decoder must match stb exactly: PNG through its fast path, and JPEG through stb itself.
void matchesStb(ballpaper::RasterDecoder& decoder,bool jpeg) {
  const auto bytes=encoded(jpeg);int width=0,height=0,channels=0;
  auto* reference=stbi_load_from_memory(bytes.data(),static_cast<int>(bytes.size()),&width,&height,&channels,4);
  check(reference,"Reference decode failed");
  const auto decoded=decoder.decode(bytes.data(),bytes.size(),0);
  const bool same=decoded && decoded->width==width && decoded->height==height
    && std::memcmp(decoded->pixels.data(),reference,decoded->pixels.size())==0;
  stbi_image_free(reference);
  check(same,jpeg?"JPEG did not decode like stb":"PNG fast path differs from stb");
}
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
    // Thumbnails live in one folder per size.
    const auto thumbnails=[&]{std::vector<std::filesystem::path> files;
      for(const auto& entry:std::filesystem::recursive_directory_iterator(std::filesystem::path(cache)/"ballpaper/thumbnails"))
        if(entry.is_regular_file())files.push_back(entry.path());
      return files;};
    check(!thumbnails().empty(),"No thumbnail was cached");
    for(const auto& file:thumbnails()) {
      check(file.extension()==".thumb","Thumbnail is not a .thumb file");
      std::ifstream in(file,std::ios::binary);std::array<std::uint32_t,5> header{};in.read(reinterpret_cast<char*>(header.data()),sizeof(header));
      check(header[0]==0x50544832,"Thumbnail is not in the WebP format");
    }
    for(const auto& file:thumbnails())std::ofstream(file)<<"damaged cache";
    warm=decoder.loadFile(path,4,false);check(warm && warm->rgba==small->rgba,"Damaged thumbnail did not regenerate");
    // A legacy raw PTH1 thumbnail at the same path must be ignored and replaced.
    for(const auto& file:thumbnails()) {
      const std::array<std::uint32_t,5> legacy{0x50544831,static_cast<std::uint32_t>(small->width),static_cast<std::uint32_t>(small->height),12,8};
      std::vector<std::uint8_t> wrong(small->rgba.size(),0x7f);
      std::ofstream out(file,std::ios::binary);out.write(reinterpret_cast<const char*>(legacy.data()),sizeof(legacy));
      out.write(reinterpret_cast<const char*>(wrong.data()),static_cast<std::streamsize>(wrong.size()));
    }
    warm=decoder.loadFile(path,4,false);check(warm && warm->rgba==small->rgba && warm->width==small->width,"Legacy raw thumbnail was read");
    matchesStb(decoder,false);matchesStb(decoder,true);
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
