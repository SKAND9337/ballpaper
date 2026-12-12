#include "event_hooks.h"
#include "settings.h"
namespace ballpaper {
void validateEventHooks(const Json& config) {
  if(config.value("version",1)!=1 || !config.value("hooks",Json::array()).is_array() || config.value("hooks",Json::array()).size()>16)throw std::runtime_error("Invalid event hooks");
  for(const auto& hook:config.value("hooks",Json::array())) {
    const auto event=hook.at("event").get<std::string>();if(event!="wallpaper" && event!="stop")throw std::runtime_error("Hook event must be wallpaper or stop");
    if(!hook.at("argv").is_array() || hook["argv"].empty() || hook["argv"].size()>64)throw std::runtime_error("Hooks need an executable and arguments");
    for(const auto& arg:hook["argv"])if(!arg.is_string() || arg.get_ref<const std::string&>().size()>8192 || arg.get_ref<const std::string&>().find('\0')!=std::string::npos)throw std::runtime_error("Invalid hook argument");
    if(hook["argv"][0].get<std::string>().empty())throw std::runtime_error("Hook executable cannot be empty");
  }
}
void EventHooks::emit(const std::string& event,const std::string& output,const Json& assignment) {
  try {
    const auto path=settingsPath("hooks.toml");if(!fs::exists(path))return;
    const auto config=readSettings(path);validateEventHooks(config);
    for(const auto& hook:config.value("hooks",Json::array()))if(hook.at("event")==event) {
      tick();if(running.size()>=8)throw std::runtime_error("Too many running event hooks");
      auto args=hook.at("argv").get<std::vector<std::string>>();
      // Each placeholder is a whole argument; wallpaper names are never shell code.
      for(auto& arg:args) {
        if(arg=="{path}")arg=assignment.value("path","");else if(arg=="{output}")arg=output;
        else if(arg=="{event}")arg=event;else if(arg=="{mode}")arg=assignment.value("mode","");
      }
      running.push_back({std::make_unique<Child>(args,"/dev/null","/dev/null"),std::chrono::steady_clock::now()+std::chrono::seconds(15)});
    }
  }catch(const std::exception& e){error=e.what();}
}
void EventHooks::tick() {
  std::erase_if(running,[&](auto& job){
    if(const auto code=job.child->poll()){if(*code)error="Event hook exited with status "+std::to_string(*code);return true;}
    if(std::chrono::steady_clock::now()>=job.deadline){job.child->stop();error="Event hook exceeded 15 seconds";return true;}
    return false;
  });
}
Json EventHooks::status() const {return {{"running",running.size()},{"error",error}};}
}
