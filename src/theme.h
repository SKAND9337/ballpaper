#pragma once
#include "process.h"
namespace ballpaper {
bool validHex(const std::string& value);
Json generatePalette(const fs::path& image, const std::string& scheme, const std::atomic_bool* alive = nullptr);
void selectPaletteMode(Json& palette, const std::string& mode);
void setPaletteRole(Json& palette, const std::string& role, const std::string& mode, const std::string& color);
void applyPalette(const Json& palette, const std::atomic_bool* alive = nullptr);
void validatePalette(const Json& palette);
fs::path palettePath();
}
