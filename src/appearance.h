#pragma once
#include "model.h"
namespace papers {
struct Appearance {
  float opacity = 75; // Background percentage; foreground content stays opaque.
  bool glassButtons = true;
  bool operator==(const Appearance&) const = default;
};
fs::path appearancePath();
Appearance loadAppearance();
void saveAppearance(const Appearance& appearance);
}
