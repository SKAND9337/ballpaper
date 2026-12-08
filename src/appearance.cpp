#include "appearance.h"
#include "layer_config.h"
#include <cmath>
#include <fstream>
namespace papers {
namespace {
void validate(const Appearance& a) {
  if (!std::isfinite(a.opacity) || a.opacity < 0 || a.opacity > 100)
    throw std::runtime_error("Background opacity must be between 0 and 100 percent");
}
}
fs::path appearancePath() { return layerConfigPath().parent_path() / "appearance.json"; }
Appearance loadAppearance() {
  const auto path = appearancePath();
  if (!fs::exists(path)) return {};
  if (fs::file_size(path) > 65536) throw std::runtime_error("Appearance settings file is too large");
  std::ifstream input(path); const auto data = Json::parse(input);
  if (data.value("version", 1) != 1) throw std::runtime_error("Unsupported appearance settings version");
  Appearance a{data.value("background_opacity", 75.0F), data.value("glass_buttons", true)};
  validate(a); return a;
}
void saveAppearance(const Appearance& a) {
  validate(a); writeState(appearancePath(), {{"version", 1}, {"background_opacity", a.opacity}, {"glass_buttons", a.glassButtons}});
}
}
