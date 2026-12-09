#include "effect_library.h"
#include "transition_config.h"
#include <fstream>
#include <cstdlib>
#include <iostream>
using namespace ballpaper;
void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
int main(){
  auto temp=(fs::temp_directory_path()/"ballpaper-effect-library-XXXXXX").string();if(!mkdtemp(temp.data()))return 1;
  setenv("XDG_CONFIG_HOME",temp.c_str(),1);int result=0;
  try{
    auto library=loadEffectLibrary();require(library.effects.size()==30,"Built-ins missing");
    library.find("crossfade")->enabled=false;saveEffectLibrary(library);
    require(!loadEffectLibrary().find("crossfade")->enabled,"Removal did not persist");
    saveTransitionConfig({});require(loadTransitionConfig().effect=="crossfade","Library removal changed the saved default");
    auto path=fs::path(temp)/"my effect.json";
    writeState(path,{{"format","ballpaper-effect"},{"version",1},{"name","My fade"},{"duration_ms",1200},
      {"shader","vec4 transition(vec2 p){return mix(getFromColor(p),getToColor(p),progress);}"}});
    auto imported=readEffectImport(path);auto id=addEffect(library,imported);saveEffectLibrary(library);
    require(id.starts_with("custom-") && library.effects.size()==31,"Import not registered");
    require(addEffect(library,imported)==id && library.effects.size()==31,"Duplicate import grew library");
    TransitionConfig c{id,"right",1200};saveTransitionConfig(c);auto loaded=loadTransitionConfig();
    require(loaded.effect==id && loaded.direction=="right" && loaded.shader==imported.shader,"Renderer could not resolve imported shader");
    library.find(id)->enabled=false;saveEffectLibrary(library);
    require(loadTransitionConfig().shader==imported.shader,"Removing an effect broke a saved setting");
    const auto before=loadEffectLibrary().effects.size();
    writeState(path,{{"format","ballpaper-effect"},{"version",42},{"name","bad"}});
    bool rejected=false;try{readEffectImport(path);}catch(...){rejected=true;}
    require(rejected && loadEffectLibrary().effects.size()==before,"Bad package mutated library");
    std::ofstream(path)<<std::string(140000,'x');rejected=false;try{readEffectImport(path);}catch(...){rejected=true;}
    require(rejected,"Oversized import accepted");
    auto glsl=fs::path(temp)/"example.glsl";std::ofstream(glsl)<<imported.shader;
    require(readEffectImport(glsl).name=="example","Raw GLSL import missing");
    std::cout<<"Effect import, deduplication, persistence and saved-reference checks passed\n";
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';result=1;}
  fs::remove_all(temp);return result;
}
