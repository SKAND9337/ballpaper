#pragma once
#include "online.h"
namespace ballpaper {
fs::path wallhavenCacheDirectory();
bool isCachedWallhaven(const fs::path& path);
Item cachedWallhavenItem(Item item);
Item restoreWallhavenItem(Item item);
fs::path wallhavenDownloadDirectory(const Json& buckets, const std::string& bucket,
                                   const Json& settings, const fs::path& library);
fs::path saveWallhavenItem(Item item, const fs::path& directory,
                          const std::atomic_bool* alive = nullptr);
// Only app-owned, unreferenced cache entries older than seven days are removed.
void pruneWallhavenCache(const Json& buckets);
}
