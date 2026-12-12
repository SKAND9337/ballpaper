#include "asset_paths.h"
#include "asset_build_paths.h"
#include <vector>
namespace ballpaper {
namespace fs = std::filesystem;
fs::path resolveBallpaperAsset(const fs::path &name, const fs::path &executable,
                               const fs::path &installedRoot, const fs::path &sourceRoot,
                               const fs::path &buildRoot) {
  std::vector<fs::path> candidates{executable.parent_path().parent_path() / "share/ballpaper" / name};
  auto fromSource = [&](const fs::path &source) {
    const auto relative = name.lexically_relative("assets");
    if (!relative.empty() && *relative.begin() != "..")
      candidates.push_back(source / "vendor/noctalia-ui/assets" / relative);
    else
      candidates.push_back(source / "data" / name);
  };
  // Build directories can be nested arbitrarily. Never depend on the launch cwd or development symlinks.
  for (auto parent = executable.parent_path(); !parent.empty(); parent = parent.parent_path()) {
    if (fs::is_regular_file(parent / "meson.build"))
      fromSource(parent);
    if (parent == parent.root_path())
      break;
  }
  const auto relative = executable.lexically_relative(buildRoot);
  if (!sourceRoot.empty() && !buildRoot.empty() && !relative.empty() && *relative.begin() != ".." &&
      fs::is_regular_file(buildRoot / "build.ninja"))
    fromSource(sourceRoot);
  candidates.push_back(installedRoot / name);
  for (const auto &path : candidates)
    if (fs::is_regular_file(path))
      return path;
  return installedRoot / name;
}
fs::path ballpaperAsset(const fs::path &name) {
  return resolveBallpaperAsset(name, fs::read_symlink("/proc/self/exe"),
                               fs::path(BALLPAPER_INSTALL_ASSETS).parent_path(), BALLPAPER_BUILD_SOURCE,
                               BALLPAPER_BUILD_DIRECTORY);
}
} // namespace ballpaper
