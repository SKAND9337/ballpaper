#pragma once
#include "model.h"
namespace ballpaper {
struct CurrentWallpaper {
  Item item;
  std::string output, bucket, workspace;
};
// Capture the displayed assignment, never a pending replacement.
std::vector<CurrentWallpaper> currentWallpapers(const Json& status);
std::vector<CurrentWallpaper> selectCurrentWallpapers(const Json& status,
    const std::string& output, bool saving);
Json currentWallpaperJson(const CurrentWallpaper& wallpaper);
fs::path keepWallpaper(const Item& item, const std::string& bucket, bool favorite,
    const fs::path& library, const std::atomic_bool* alive = nullptr);
}
