#pragma once
#include "model.h"
#include <atomic>
namespace ballpaper {
struct SearchResults { std::vector<Item> items; int page = 1, lastPage = 1; };
SearchResults searchWallhaven(const std::string& query, int page, const fs::path& library, const std::atomic_bool* alive = nullptr);
fs::path wallhavenThumbnail(const std::string& url, const std::atomic_bool* alive = nullptr);
fs::path downloadWallhaven(const Item& item, const std::atomic_bool* alive = nullptr);
SearchResults parseWallhaven(const Json& data, const fs::path& library);
}
