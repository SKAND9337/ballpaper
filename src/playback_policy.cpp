#include "playback_policy.h"
#include "settings.h"
#include <set>
namespace ballpaper {
Json defaultPlaybackPolicy(){return {{"deduplicate_audio",true},{"pause_on_battery",false},{"mute_on_battery",false},{"pause_below_percent",0}};}
void validatePlaybackPolicy(const Json& policy) {
  if(!policy.is_object())throw std::runtime_error("Invalid playback policy");
  for(const auto& [key,value]:policy.items()) {
    if(key=="deduplicate_audio" || key=="pause_on_battery" || key=="mute_on_battery") {if(!value.is_boolean())throw std::runtime_error("Playback policy switch must be boolean");}
    else if(key=="pause_below_percent") {if(!value.is_number_integer() || value.get<int>()<0 || value.get<int>()>100)throw std::runtime_error("Battery limit must be 0–100");}
    else throw std::runtime_error("Unknown playback policy: "+key);
  }
}
Json loadPlaybackPolicy(){auto value=defaultPlaybackPolicy();const auto path=settingsPath("playback.toml");if(fs::exists(path))value.update(readSettings(path));validatePlaybackPolicy(value);return value;}
void savePlaybackPolicy(const Json& config){validatePlaybackPolicy(config);writeSettings(settingsPath("playback.toml"),config);}
Json effectivePlayback(const Json& assignments,const ScheduleContext& power,const Json& policy) {
  validatePlaybackPolicy(policy);Json result=Json::object();std::set<std::string> audible;
  const bool battery=power.externalPower && !*power.externalPower;
  const bool pause=battery && (policy.value("pause_on_battery",false) || (policy.value("pause_below_percent",0)>0 && power.battery && *power.battery<=policy.value("pause_below_percent",0)));
  for(const auto& [output,assignment]:assignments.items()) {
    const bool paused=assignment.value("paused",false) || pause;
    bool muted=assignment.value("muted",true) || (battery && policy.value("mute_on_battery",false));
    const int volume=assignment.value("volume",50);bool duplicate=false;
    if(policy.value("deduplicate_audio",true) && !muted && !paused && volume>0) {
      std::error_code ec;const auto path=fs::weakly_canonical(assignment.at("path").get<std::string>(),ec).string();
      duplicate=!audible.insert(ec?assignment.at("path").get<std::string>():path).second;muted|=duplicate;
    }
    result[output]={{"paused",paused},{"muted",muted},{"volume",volume},{"duplicate_audio",duplicate},{"power_pause",pause}};
  }
  return result;
}
}
