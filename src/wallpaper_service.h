#pragma once
#include "model.h"
namespace ballpaper {
void ensureDaemon(const std::atomic_bool& alive);
// Applies directly to ballpaperd and waits for the displayed assignment.
Json applyWallpaper(const std::string& path, const std::string& output, const std::string& mode,
                    const std::atomic_bool& alive, const std::string& picker = {},
                    bool present = true, int handoffDuration = 0);
}
