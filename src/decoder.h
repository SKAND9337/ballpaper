#pragma once
#include "render/core/image_decoder.h"
#include <atomic>
#include "image_adjustments.h"

namespace ballpaper {
class RasterDecoder final : public ImageDecoder {
public:
  std::atomic_bool active = true;
  std::expected<DecodedRasterImage, std::string>
  decode(const std::uint8_t* data, std::size_t size, std::size_t maxPixels) override;
  std::expected<LoadedImageFile, std::string>
  loadFile(const std::string& path, int targetSize, bool centerSquareCrop) override;
};
// Export the same full-resolution pixels as the preview, without replacing files.
void exportAdjustedImage(const fs::path& source,const fs::path& destination,const ImageAdjustments& settings);
}
