#include "appearance.h"
#include "layer_config.h"
#include <cmath>
#include <fstream>
namespace ballpaper {
namespace {
void validate(const Appearance& a) {
  if(a.colourSource!="builtin" && a.colourSource!="noctalia")throw std::runtime_error("Unknown app colour source");
  if(a.backdrop!="none" && a.backdrop!="desktop" && a.backdrop!="custom")
    throw std::runtime_error("Unknown app backdrop source");
  if(a.backdropPath.size()>4096)throw std::runtime_error("Backdrop path is too long");
  if (!std::isfinite(a.frosting) || a.frosting < 0 || a.frosting > 100)
    throw std::runtime_error("Frosting must be between 0 and 100 percent");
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
  Appearance a{data.value("background_opacity", 75.0F), data.value("glass_buttons", true),
    data.value("frosting", 50.0F), data.value("backdrop",data.value("wallpaper_backdrop",false)?std::string("desktop"):std::string("none")),
    data.value("backdrop_path",std::string{}), data.value("colour_source",std::string("builtin"))};
  validate(a); return a;
}
void saveAppearance(const Appearance& a) {
  validate(a); writeState(appearancePath(), {{"version", 1}, {"background_opacity", a.opacity}, {"glass_buttons", a.glassButtons},
    {"frosting", a.frosting}, {"backdrop", a.backdrop}, {"backdrop_path",a.backdropPath}, {"colour_source",a.colourSource}});
}
std::string desktopBackdropPath(const Json& outputs,const std::string& display) {
  if(!outputs.is_array())return {};
  for(const auto& row:outputs) {
    if(!row.is_object() || !row.value("running",false))continue;
    if(row.value("name",std::string{})!=display && !(display.empty() && outputs.size()==1))continue;
    if(!row.contains("current") || !row["current"].is_object())return {};
    return row["current"].value("path",std::string{});
  }
  return {};
}
}
