#include "decoder.h"
#include "process.h"
#include "online.h"
#include "render/core/image_orientation.h"
#include "render/core/image_resize.h"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <limits>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_MAX_DIMENSIONS 32768
#include <stb/stb_image.h>
#include <webp/decode.h>

namespace papers {
namespace {
constexpr std::size_t maxFile = 128 * 1024 * 1024;
constexpr std::size_t maxImagePixels = 64 * 1024 * 1024;
}
std::expected<DecodedRasterImage, std::string>
RasterDecoder::decode(const std::uint8_t* data, std::size_t size, std::size_t maxPixels) {
  if (!data || !size || size > maxFile) return std::unexpected("Empty or oversized image");
  const bool webp = size >= 12 && std::memcmp(data, "RIFF", 4) == 0 && std::memcmp(data + 8, "WEBP", 4) == 0;
  int width = 0, height = 0, channels = 0;
  const bool valid = webp ? WebPGetInfo(data, size, &width, &height)
    : stbi_info_from_memory(data, static_cast<int>(size), &width, &height, &channels);
  const auto limit = maxPixels ? std::min(maxPixels, maxImagePixels) : maxImagePixels;
  if (!valid || width <= 0 || height <= 0 || width > 32768 || height > 32768
      || static_cast<std::size_t>(width) > limit / static_cast<std::size_t>(height))
    return std::unexpected("Invalid image or image exceeds the 64-megapixel limit");
  DecodedRasterImage result{{}, width, height};
  result.pixels.resize(static_cast<std::size_t>(width) * height * 4);
  if (webp) {
    if (!WebPDecodeRGBAInto(data, size, result.pixels.data(), result.pixels.size(), width * 4))
      return std::unexpected("Could not decode WebP image");
  } else {
    auto* rgba = stbi_load_from_memory(data, static_cast<int>(size), &width, &height, &channels, 4);
    if (!rgba) return std::unexpected("Could not decode PNG/JPEG image");
    std::memcpy(result.pixels.data(), rgba, result.pixels.size());
    stbi_image_free(rgba);
  }
  applyImageOrientation(result.pixels, result.width, result.height, exifOrientation(data, size));
  return result;
}
std::expected<LoadedImageFile, std::string>
RasterDecoder::loadFile(const std::string& path, int targetSize, bool centerSquareCrop) {
  fs::path source;
  try { source = path.starts_with("https://") ? wallhavenThumbnail(path, &active) : mediaPoster(path, &active); }
  catch (const std::exception& e) { return std::unexpected(e.what()); }
  std::ifstream file(source, std::ios::binary | std::ios::ate);
  if (!file) return std::unexpected("Cannot open image: " + path);
  const auto length = file.tellg();
  if (length <= 0 || length > static_cast<std::streamoff>(maxFile))
    return std::unexpected("Empty or oversized image file");
  std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
  file.seekg(0);
  if (!file.read(reinterpret_cast<char*>(bytes.data()), length)) return std::unexpected("Image read failed");
  auto decoded = decode(bytes.data(), bytes.size(), maxImagePixels);
  if (!decoded) return std::unexpected(decoded.error());
  LoadedImageFile image{std::move(decoded->pixels), decoded->width, decoded->height, decoded->width, decoded->height};
  if (centerSquareCrop) {
    const int side = std::min(image.width, image.height);
    std::vector<std::uint8_t> cropped(static_cast<std::size_t>(side) * side * 4);
    for (int y = 0; y < side; ++y)
      std::memcpy(cropped.data() + static_cast<std::size_t>(y) * side * 4,
        image.rgba.data() + (static_cast<std::size_t>(y + (image.height - side) / 2) * image.width
        + (image.width - side) / 2) * 4, static_cast<std::size_t>(side) * 4);
    image.rgba = std::move(cropped); image.width = side; image.height = side;
  }
  if (targetSize > 0 && std::max(image.width, image.height) > targetSize) {
    const auto extent = fitImageWithin(image.width, image.height, targetSize, targetSize);
    image.rgba = resizeToRgba(image.rgba.data(), image.width, image.height, ResizeSourceLayout::Rgba,
      extent.width, extent.height);
    if (image.rgba.empty()) return std::unexpected("Image resize failed");
    image.width = extent.width; image.height = extent.height;
  }
  return image;
}
}
