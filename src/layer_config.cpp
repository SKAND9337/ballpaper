#include "layer_config.h"
#include "theme.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
namespace papers {
fs::path layerConfigPath() {
  if (const auto* base = std::getenv("XDG_CONFIG_HOME"); base && *base) return fs::path(base) / "papers/layer.json";
  if (const auto* home = std::getenv("HOME"); home && *home) return fs::path(home) / ".config/papers/layer.json";
  throw std::runtime_error("HOME is not set");
}
void validateLayerConfig(const LayerConfig& c) {
  auto range = [](float value, float low, float high, const char* name) {
    if (!std::isfinite(value) || value < low || value > high)
      throw std::runtime_error(std::string("Invalid layer setting: ") + name);
  };
  range(c.height, 10, 100, "height_percent"); range(c.position, 0, 100, "position_percent");
  range(c.gap, 0, 80, "gap"); range(c.angle, -35, 35, "angle");
  range(c.radius, 0, 80, "corner_radius"); range(c.borderWidth, 0, 12, "border_width");
  if (!validHex(c.borderColor)) throw std::runtime_error("Border colour must be #RRGGBB");
}
LayerConfig loadLayerConfig() {
  const auto path = layerConfigPath();
  if (!fs::exists(path)) return {};
  if (fs::file_size(path) > 65536) throw std::runtime_error("Layer settings file is too large");
  std::ifstream input(path); const auto json = Json::parse(input);
  if (json.value("version", 1) != 1) throw std::runtime_error("Unsupported layer settings version");
  LayerConfig c;
  c.height = json.value("height_percent", c.height); c.position = json.value("position_percent", c.position);
  c.gap = json.value("gap", c.gap); c.angle = json.value("angle", c.angle);
  c.radius = json.value("corner_radius", c.radius); c.borderWidth = json.value("border_width", c.borderWidth);
  c.borderColor = json.value("border_color", c.borderColor); c.directory = json.value("directory", c.directory);
  validateLayerConfig(c); return c;
}
void saveLayerConfig(const LayerConfig& c) {
  validateLayerConfig(c);
  writeState(layerConfigPath(), {{"version", 1}, {"height_percent", c.height}, {"position_percent", c.position},
    {"gap", c.gap}, {"angle", c.angle}, {"corner_radius", c.radius}, {"border_width", c.borderWidth},
    {"border_color", c.borderColor}, {"directory", c.directory}});
}
float sliceDistance(float x, float y, float width, float height, float slope, float radius) {
  // Round a sheared rectangle in perpendicular side-distance space. Shared with the shader for hit-testing.
  const float normal = std::sqrt(1 + slope * slope);
  const float r = std::min({radius, width / (2 * normal), height / 2});
  const float dx = (std::abs(x - slope * y) - width / 2) / normal + r;
  const float dy = std::abs(y) - height / 2 + r;
  return std::hypot(std::max(dx, 0.0F), std::max(dy, 0.0F)) + std::min(std::max(dx, dy), 0.0F) - r;
}
}
