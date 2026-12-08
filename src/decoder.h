#pragma once
#include "render/core/image_decoder.h"
#include <atomic>

namespace ballpaper {
class RasterDecoder final : public ImageDecoder {
public:
  std::atomic_bool active = true;
  std::expected<DecodedRasterImage, std::string>
  decode(const std::uint8_t* data, std::size_t size, std::size_t maxPixels) override;
  std::expected<LoadedImageFile, std::string>
  loadFile(const std::string& path, int targetSize, bool centerSquareCrop) override;
};
}
