#pragma once
#include "model.h"
#include <functional>
namespace papers {
using ApplyWallpaper = std::function<void(const std::string&, const std::string&, const std::atomic_bool&)>;
void runSlices(const fs::path& directory, const std::string& output, ApplyWallpaper apply);
}
