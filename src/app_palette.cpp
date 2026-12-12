#include "app_palette.h"
#include "theme.h"
#include "theme_model.h"
#include "process.h"
#include <fstream>

namespace ballpaper {
namespace {
const std::vector<std::pair<std::string,unsigned AppPalette::*>> roles{
  {"primary",&AppPalette::primary},{"on_primary",&AppPalette::onPrimary},
  {"secondary",&AppPalette::secondary},{"tertiary",&AppPalette::tertiary},
  {"surface",&AppPalette::surface},{"on_surface",&AppPalette::onSurface},
  {"on_surface_variant",&AppPalette::muted},{"surface_container_low",&AppPalette::sidebar},
  {"surface_container",&AppPalette::container},{"surface_container_high",&AppPalette::elevated},
  {"surface_container_highest",&AppPalette::hover},{"outline",&AppPalette::outline},
  {"error",&AppPalette::error},{"on_error",&AppPalette::onError}};
}
fs::path noctaliaAppPalettePath(){return configDirectory()/"noctalia-ui.json";}
AppPalette loadNoctaliaAppPalette() {
  const auto path=noctaliaAppPalettePath();
  if(!fs::exists(path))throw std::runtime_error("No Noctalia palette yet. Start Noctalia and connect below.");
  if(fs::file_size(path)>65536)throw std::runtime_error("Noctalia palette is too large.");
  std::ifstream input(path);const auto data=Json::parse(input);
  if(data.at("version")!=1)throw std::runtime_error("Unsupported Noctalia palette version.");
  AppPalette result;result.mode=data.at("mode").get<std::string>();
  if(result.mode!="dark" && result.mode!="light")throw std::runtime_error("Invalid Noctalia colour mode.");
  for(const auto& [role,member]:roles) {
    const auto value=data.at("colors").at(role).get<std::string>();
    if(!validHex(value))throw std::runtime_error("Invalid Noctalia colour: "+role);
    result.*member=std::stoul(value.substr(1),nullptr,16);
  }
  return result;
}
bool AppPaletteFollower::refresh(const std::string& source) {
  const auto previous=palette;const auto previousStatus=status;
  if(source=="ballpaper") {try{const auto p=upgradeTheme(Json::parse(std::ifstream(palettePath())));palette.mode=themeMode(p["theme"].value("mode_policy","dark"));for(const auto& [role,member]:roles)if(p["colors"].contains(role))palette.*member=std::stoul(p["colors"][role][palette.mode]["color"].get<std::string>().substr(1,6),nullptr,16);status="Ballpaper theme · "+palette.mode;}catch(...){status="Save a Ballpaper palette to apply its colours.";}}
  else if(source!="noctalia") {palette={};hasNoctalia=false;status="Ballpaper's built-in colours.";}
  else try {
    palette=loadNoctaliaAppPalette();hasNoctalia=true;
    status="Following Noctalia · "+palette.mode+" · updates automatically";
  }catch(const std::exception&) {
    status=hasNoctalia?"Noctalia palette unavailable · keeping the last valid colours."
      :"Using built-in colours until Noctalia supplies a palette. Connect below.";
  }
  return palette!=previous || status!=previousStatus;
}
void connectNoctaliaAppPalette(const std::atomic_bool* alive) {
  const auto input=configDirectory()/"noctalia-ui.template.json";
  Json value{{"version",1},{"mode","{{ mode }}"},{"colors",Json::object()}};
  for(const auto& [role,member]:roles)value["colors"][role]="{{ colors."+role+".default.hex }}";
  writeState(input,value);
  auto msg=[&](const std::vector<std::string>& args) {
    const auto reply=runTool(args,std::chrono::seconds(15),alive);
    if(reply.code || reply.output.starts_with("error:"))
      throw std::runtime_error("Noctalia connection failed: "+(reply.error+reply.output).substr(0,220));
  };
  // JSON string escaping is also valid for these TOML basic strings. No shell is used.
  const auto entry="{ input_path = "+Json(input.string()).dump()+", output_path = "+Json(noctaliaAppPalettePath().string()).dump()+" }";
  msg({"noctalia","msg","config-set","theme.templates.user.ballpaper_ui",entry});
  msg({"noctalia","msg","templates-apply"});
}
}
