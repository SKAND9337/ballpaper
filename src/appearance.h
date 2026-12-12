#pragma once
#include "model.h"
namespace ballpaper {
struct Appearance {
  static constexpr int logoCount = 4;
  static constexpr int defaultLogo = 2;
  float opacity = 75; // Background percentage; foreground content stays opaque.
  bool glassButtons = true;
  float frosting = 50;
  std::string colourSource = "builtin";
  int sidebarLogo = defaultLogo; // Zero keeps the original letter badge.
  bool operator==(const Appearance&) const = default;
};
fs::path appearancePath();
Appearance loadAppearance();
Appearance parseAppearance(const Json& data);
void saveAppearance(const Appearance& appearance);
}
