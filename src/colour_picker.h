#pragma once
#include "theme.h"
#include <array>
namespace ballpaper {
struct HsvColour { float hue=0, saturation=0, value=1; };
HsvColour hsvFromHex(const std::string& hex);
std::string hsvToHex(HsvColour colour);
struct ThemeSwatch { std::string role, label, hex; bool operator==(const ThemeSwatch&) const = default; };
struct BorderTheme {
  std::array<ThemeSwatch,6> colours;
  std::string source;
  bool operator==(const BorderTheme&) const = default;
};
const BorderTheme& borderTheme();
bool refreshBorderTheme();
bool validBorderThemeRole(const std::string& role);
std::string resolvedBorderColour(const std::string& custom, const std::string& role);
}
