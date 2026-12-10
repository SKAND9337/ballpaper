#pragma once
#include "process.h"
#include <functional>

namespace ballpaper {
struct NoctaliaFavorite {
  std::string source, palette, mode;
};
// Input is native Noctalia's merged configuration export.
std::optional<NoctaliaFavorite> parseNoctaliaFavorite(const std::string& input, const fs::path& wallpaper);
std::optional<NoctaliaFavorite> loadNoctaliaFavorite(const fs::path& wallpaper, const std::atomic_bool* alive);
void applyNoctaliaFavorite(const NoctaliaFavorite& preset, const std::atomic_bool* alive,
                          const std::function<bool()>& current);
}
