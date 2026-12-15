#pragma once
#include <atomic>
#include <filesystem>
#include <string>

namespace ballpaper {
// Runs on a worker. Returns false for cancellation; throws for portal failures.
bool setPortalWallpaper(const std::filesystem::path& file, const std::string& target,
                        const std::atomic_bool& alive);
}
