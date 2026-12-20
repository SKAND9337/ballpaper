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
// Each thumbnail size directory is pruned, oldest first, toward this many bytes.
constexpr std::uintmax_t thumbnailBudget = 192ULL * 1024 * 1024;
struct ThumbnailWarm { bool created = false, failed = false, full = false; std::uintmax_t bytes = 0; };
// Writes the cached thumbnail for a local still image, if it is missing. Nothing is set when it
// was already cached or is a video. A source that failed is not retried until it changes.
// Checks the shared disk budget at insertion and never evicts existing thumbnails.
ThumbnailWarm warmThumbnail(const fs::path& source, int targetSize, std::uintmax_t budget = thumbnailBudget);
// Bytes of cached thumbnails at this size.
std::uintmax_t thumbnailCacheBytes(int targetSize);
// Export the same full-resolution pixels as the preview, without replacing files.
void exportAdjustedImage(const fs::path& source,const fs::path& destination,const ImageAdjustments& settings);
}
