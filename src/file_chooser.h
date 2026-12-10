#pragma once
#include <atomic>
#include <filesystem>
#include <vector>
namespace ballpaper {
// Runs on a worker; an empty result means the user cancelled.
std::vector<std::filesystem::path> chooseFiles(const std::string& title, bool folder,
    bool multiple, const std::filesystem::path& initial, const std::atomic_bool& alive);
}
