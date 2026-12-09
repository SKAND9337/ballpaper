#include "effect_library.h"
#include "transition_config.h"
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <sstream>
namespace ballpaper {
namespace {
constexpr std::array descriptions{
 "Switch immediately, without animation.","Blend gently from one wallpaper to the next.","Push the old wallpaper off the display.","Reveal the new wallpaper behind a moving edge.","Reveal the new image through scattered pixels.",
 "Move through a sunlit, three-dimensional arcade.","Rotate a set of slats to reveal the next image.","Lift a scalloped photo cutout into colour.",
 "Warp the image through an arcane distortion.","Sweep a flowing red veil across the image.","Open a patterned, fractal iris.","Tear through a ghostly, translucent veil.","Reveal the image through a radial pattern.","Wash the scene with a diagonal red wave.","Weave the next wallpaper through curling vines.","Transform the scene through a dark, shifting veil.",
 "Burn away the old wallpaper.","Sweep across the scene with CRT scanlines.","Disperse the wallpaper into a cloud of dust.","Break the scene into digital glitches.","Open a circular aperture.","Melt the old image away.","Sweep a soft wave across the screen.","Let the old image collapse like sand.","Shatter the scene into falling fragments.","Drop the wallpaper away as falling tiles.","Slide through a rippling VHS distortion.","Beam the new wallpaper into view.","Open a set of horizontal blinds.","Sweep away the previous wallpaper."};
std::string identity(const EffectDefinition& e) {
  std::uint64_t hash=14695981039346656037ULL;
  for(unsigned char c:e.name+"\n"+e.shader){hash^=c;hash*=1099511628211ULL;}
  std::ostringstream out;out<<"custom-"<<std::hex<<std::setw(16)<<std::setfill('0')<<hash;return out.str();
}
void validate(const EffectDefinition& e) {
  if(e.name.empty() || e.name.size()>80 || e.description.size()>500 || e.shader.empty() || e.shader.size()>65536)
    throw std::runtime_error("Effect needs a name (up to 80 characters) and a shader (up to 64 KiB).");
  if(e.duration<100 || e.duration>5000)throw std::runtime_error("Effect duration must be between 100 and 5000 ms.");
  if(e.shader.find('\0')!=std::string::npos)throw std::runtime_error("Shader contains a null character.");
}
}
const EffectDefinition* EffectLibrary::find(std::string_view id) const {
  auto it=std::ranges::find(effects,id,&EffectDefinition::id);return it==effects.end()?nullptr:&*it;
}
EffectDefinition* EffectLibrary::find(std::string_view id) {
  auto it=std::ranges::find(effects,id,&EffectDefinition::id);return it==effects.end()?nullptr:&*it;
}
fs::path effectLibraryPath(){return configDirectory()/"effects.json";}
EffectLibrary loadEffectLibrary(){
  EffectLibrary library;
  for(std::size_t i=0;i<transitionEffects.size();++i){
    const auto id=transitionEffects[i];
    library.effects.push_back({std::string(id),std::string(transitionLabels[i]),descriptions[i],{},
      isStudioTransition(id)?studioDuration(id):communityDuration(id),true});
  }
  const auto path=effectLibraryPath();if(!fs::exists(path))return library;
  if(fs::file_size(path)>8*1024*1024)throw std::runtime_error("Effect library is too large.");
  std::ifstream in(path);auto data=Json::parse(in);
  if(data.value("version",0)!=1)throw std::runtime_error("Unsupported effect library version.");
  for(const auto& row:data.value("custom",Json::array())){
    EffectDefinition e{row.at("id"),row.at("name"),row.value("description",""),row.at("shader"),row.value("duration_ms",1000)};
    validate(e);if(e.id!=identity(e) || library.find(e.id))throw std::runtime_error("Invalid or duplicate imported effect ID.");
    library.effects.push_back(std::move(e));
    if(library.effects.size()>94)throw std::runtime_error("The library supports up to 64 imported effects.");
  }
  for(const auto& id:data.value("hidden",std::vector<std::string>{}))if(auto* e=library.find(id))e->enabled=false;
  return library;
}
void saveEffectLibrary(const EffectLibrary& library){
  Json custom=Json::array();std::vector<std::string> hidden;
  for(const auto& e:library.effects){
    if(!e.enabled)hidden.push_back(e.id);
    if(e.custom()){
      validate(e);if(e.id!=identity(e))throw std::runtime_error("Invalid imported effect ID.");
      custom.push_back({{"id",e.id},{"name",e.name},{"description",e.description},{"shader",e.shader},{"duration_ms",e.duration}});
    }
  }
  if(custom.size()>64)throw std::runtime_error("The library supports up to 64 imported effects.");
  const Json data{{"version",1},{"custom",custom},{"hidden",hidden}};
  if(data.dump(2).size()>8*1024*1024)throw std::runtime_error("Effect library is too large.");
  writeState(effectLibraryPath(),data);
}
EffectDefinition readEffectImport(const fs::path& path){
  if(!fs::is_regular_file(path) || fs::file_size(path)>131072)throw std::runtime_error("Choose an effect JSON or GLSL file smaller than 128 KiB.");
  std::ifstream in(path);std::string source((std::istreambuf_iterator<char>(in)),{});
  EffectDefinition e;
  if(path.extension()==".glsl")e={"",path.stem().string(),"Imported GLSL transition",source,1000};
  else {
    auto data=Json::parse(source);
    if(data.value("format","")!="ballpaper-effect" || data.value("version",0)!=1)throw std::runtime_error("Expected a Ballpaper effect package (version 1) or a .glsl transition.");
    e={"",data.at("name"),data.value("description","Imported transition"),data.at("shader"),data.value("duration_ms",1000)};
  }
  validate(e);e.id=identity(e);return e;
}
std::string addEffect(EffectLibrary& library,EffectDefinition effect){
  validate(effect);effect.id=identity(effect);
  if(auto* existing=library.find(effect.id))existing->enabled=true;
  else{if(library.effects.size()>=94)throw std::runtime_error("The library supports up to 64 imported effects.");library.effects.push_back(effect);}
  return effect.id;
}
std::string effectName(std::string_view id){
  auto it=std::ranges::find(transitionEffects,id);
  if(it!=transitionEffects.end())return std::string(transitionLabels[it-transitionEffects.begin()]);
  try{auto library=loadEffectLibrary();if(auto* e=library.find(id))return e->name;}catch(...){}
  return std::string(id);
}
}
