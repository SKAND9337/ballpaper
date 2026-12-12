#pragma once
#include "theme_model.h"
namespace ballpaper {
struct ThemeImportOptions {
  fs::path source, state;
  std::vector<std::pair<fs::path, fs::path>> relocate;
};
Json importNoctaliaThemes(const ThemeImportOptions &options = {}, const std::atomic_bool *alive = nullptr);
Json exportNoctaliaThemes(const fs::path &destination, const std::atomic_bool *alive = nullptr);
Json importedThemeAssociations();
Json relocateThemeAssociations(const fs::path &from, const fs::path &to);
fs::path noctaliaConfigDirectory();
fs::path noctaliaStateDirectory();
} // namespace ballpaper
