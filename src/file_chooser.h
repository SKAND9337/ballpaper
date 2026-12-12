#pragma once
#include <atomic>
#include <filesystem>
#include <vector>
namespace ballpaper {
enum class FileKind { Media, LookPack, ThemeBundle };
// Runs on a worker; an empty result means the user cancelled.
std::vector<std::filesystem::path> chooseFiles(const std::string& title, bool folder,
    bool multiple, const std::filesystem::path& initial, const std::atomic_bool& alive, FileKind kind=FileKind::Media);
}
