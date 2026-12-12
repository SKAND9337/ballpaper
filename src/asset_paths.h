#pragma once
#include <filesystem>
namespace ballpaper {
std::filesystem::path resolveBallpaperAsset(const std::filesystem::path &name,
                                            const std::filesystem::path &executable,
                                            const std::filesystem::path &installedRoot,
                                            const std::filesystem::path &sourceRoot = {},
                                            const std::filesystem::path &buildRoot = {});
std::filesystem::path ballpaperAsset(const std::filesystem::path &name);
} // namespace ballpaper
