#include "look_pack.h"
#include "settings.h"
#include "appearance.h"
#include "layer_config.h"
#include "transition_config.h"
#include "theme.h"
#include "process.h"
#include <fstream>
#include <set>
#include <unistd.h>
namespace ballpaper {
namespace {
const std::set<std::string> allowed{"appearance","layer","library_transition","schedule_transition","palette"};
fs::path destination(const std::string& name) {
  if(name=="appearance")return appearancePath();if(name=="layer")return layerConfigPath();
  if(name=="palette")return palettePath();return transitionConfigPath(name=="library_transition"?TransitionUse::Library:TransitionUse::Schedule);
}
void portableEffects(const Json& value) {
  if(value.is_object())for(const auto& [key,child]:value.items()) {
    if((key=="effect" || key=="departure_effect" || key=="expansion_effect") && child.is_string() && child.get<std::string>().starts_with("custom-"))throw std::runtime_error("Look packs currently support built-in effects; choose built-in effects before exporting");
    portableEffects(child);
  }else if(value.is_array())for(const auto& child:value)portableEffects(child);
  else if(value.is_string() && value.get<std::string>().starts_with("custom-"))throw std::runtime_error("Custom effects must be imported separately");
}
}
void validateLookPack(const Json& pack) {
  if(!pack.is_object() || pack.value("format","")!="ballpaper-look" || pack.value("version",0)!=1 || !pack.at("settings").is_object() || pack["settings"].empty())throw std::runtime_error("Invalid Ballpaper look pack");
  for(const auto& [name,value]:pack["settings"].items()) {
    if(!allowed.contains(name) || !value.is_object())throw std::runtime_error("Unsupported look pack section: "+name);
    if(name=="appearance")parseAppearance(value);
    else if(name=="layer") {portableEffects(value);parseLayerConfig(value);}
    else if(name=="palette")validatePalette(value);
    else {portableEffects(value);parseTransitionConfig(value,name=="library_transition"?TransitionUse::Library:TransitionUse::Schedule);}
  }
}
Json makeLookPack() {
  Json pack{{"format","ballpaper-look"},{"version",1},{"settings",Json::object()}};
  for(const auto& name:allowed) {
    const auto path=destination(name);if(!fs::is_regular_file(path))continue;
    auto value=name=="palette"?Json::parse(std::ifstream(path)):readSettings(path);
    if(name=="layer"){value.erase("directory");value.erase("desktop_frost");}if(name=="palette")value.erase("wallpaper");
    pack["settings"][name]=value;
  }
  // A fresh installation still has an exportable default appearance.
  if(pack["settings"].empty())pack["settings"]["appearance"]={{"version",1}};
  validateLookPack(pack);return pack;
}
fs::path importLookPack(const Json& pack) {
  validateLookPack(pack);const auto config=configDirectory();fs::create_directories(config);
  SessionLock lock(config/"look-pack.lock");if(!lock.acquired())throw std::runtime_error("Another look pack is being imported");
  auto pattern=(config/"look-backup-XXXXXX").string();if(!mkdtemp(pattern.data()))throw std::runtime_error("Cannot create look pack backup");
  const fs::path backup=pattern;
  struct Old {fs::path path,backup;bool existed;};std::vector<Old> previous;
  // Snapshot every destination before changing any settings.
  for(const auto& [name,value]:pack["settings"].items()) {
    const auto path=destination(name),copy=backup/path.filename();const bool existed=fs::exists(path);
    if(existed)fs::copy_file(path,copy);previous.push_back({path,copy,existed});
  }
  try {
    for(const auto& [name,original]:pack["settings"].items()) {
      auto value=original;
      if(name=="layer") {
        value.erase("directory");const auto existing=readSettings(layerConfigPath());
        if(existing.contains("directory"))value["directory"]=existing["directory"];
        // Desktop capture is a local opt-in, never enabled by someone else's look pack.
        value["desktop_frost"]=existing.value("desktop_frost",false);
      }
      if(name=="palette") {value.erase("wallpaper");writeState(palettePath(),value);}else writeSettings(destination(name),value);
    }
  }catch(...) {
    const auto failure=std::current_exception();
    for(const auto& old:previous) {
      if(old.existed){std::ifstream input(old.backup,std::ios::binary);writeFileAtomic(old.path,std::string(std::istreambuf_iterator<char>(input),{}));}
      else {std::error_code ec;fs::remove(old.path,ec);}
    }
    std::rethrow_exception(failure);
  }
  return backup;
}
}
