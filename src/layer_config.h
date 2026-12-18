#pragma once
#include "model.h"
#include "layout_style.h"
namespace ballpaper {
struct LayerConfig {
  float height = 100, position = 50, gap = 0, angle = 0, radius = 0, borderWidth = 0;
  std::string borderColor = "#ffffff", directory, view = "slices";
  std::array<LayoutStyle,galleryIds.size()> layouts=defaultLayoutStyles();
  std::string borderThemeRole;
  bool desktopFrost = false;
  bool operator==(const LayerConfig&) const = default;
};
fs::path layerConfigPath();
LayerConfig loadLayerConfig();
LayerConfig parseLayerConfig(const Json& json,int legacyGlobalDuration=300);
void saveLayerConfig(const LayerConfig& config);
void validateLayerConfig(const LayerConfig& config);
// Coordinates use the centre of the band; positive angles lean right at the bottom.
float sliceDistance(float x, float y, float width, float height, float slope, float radius);
}
