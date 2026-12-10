#pragma once
#include "model.h"
namespace ballpaper {
struct Appearance {
  float opacity = 75; // Background percentage; foreground content stays opaque.
  bool glassButtons = true;
  float frosting = 50;
  std::string colourSource = "builtin";
  bool operator==(const Appearance&) const = default;
};
fs::path appearancePath();
Appearance loadAppearance();
void saveAppearance(const Appearance& appearance);
}
