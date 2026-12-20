#pragma once
#include "decoder.h"
#include <optional>

namespace ballpaper {
// Freedesktop cache tiers; requests above 1024 are not stored in this cache.
int desktopThumbnailTier(int requested);
bool isDesktopThumbnailFile(const fs::path& path);
struct DesktopThumbnailSource {
  fs::path path;
  std::string uri;
  std::uintmax_t size=0;
  std::int64_t seconds=0,nanoseconds=0;
  bool operator==(const DesktopThumbnailSource&)const=default;
};
// Only readable local originals outside the thumbnail cache are eligible.
std::optional<DesktopThumbnailSource> desktopThumbnailSource(const fs::path& path);
fs::path desktopThumbnailPath(const DesktopThumbnailSource& source,int tier);
// Reads the smallest valid tier at least as large as requested, preserving aspect ratio.
std::optional<LoadedImageFile> readDesktopThumbnail(const DesktopThumbnailSource& source,int requested);
// Lossless PNG, unedited and uncropped. Does not prune anyone's shared cache.
ThumbnailWarm writeDesktopThumbnail(const DesktopThumbnailSource& source,int tier,
                                     const LoadedImageFile& image,ThumbnailWriteBudget* budget=nullptr);
}
