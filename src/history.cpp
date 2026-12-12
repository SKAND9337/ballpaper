#include "history.h"
namespace ballpaper {
Json outputHistory(const Json& state,const std::string& output) {
  return state.value("history",Json::object()).value(output,Json{{"cursor",-1},{"entries",Json::array()}});
}
void validateHistory(const Json& state) {
  if(!state.contains("history"))return;
  if(!state["history"].is_object() || state["history"].size()>64)throw std::runtime_error("Invalid wallpaper history");
  for(const auto& history:state["history"]) {
    if(!history.is_object() || !history.at("entries").is_array() || history["entries"].size()>64 || !history.at("cursor").is_number_integer())throw std::runtime_error("Invalid wallpaper history entries");
    const int cursor=history["cursor"];
    if(cursor< -1 || cursor>=static_cast<int>(history["entries"].size()) || (cursor==-1 && !history["entries"].empty()))throw std::runtime_error("Invalid wallpaper history position");
    for(const auto& entry:history["entries"])if(!entry.is_object() || !entry.at("path").is_string() || !fs::path(entry["path"].get<std::string>()).is_absolute() || !entry.at("mode").is_string() || !validMode(entry["mode"]))throw std::runtime_error("Invalid wallpaper history assignment");
  }
}
void recordHistory(Json& state,const std::string& output,const Json& assignment,long long timestamp) {
  auto history=outputHistory(state,output);auto& entries=history["entries"];const int cursor=history["cursor"];
  Json entry{{"path",assignment.at("path")},{"mode",assignment.at("mode")},{"timestamp",timestamp}};
  const auto same=[&](const Json& a){return a.at("path")==entry["path"] && a.at("mode")==entry["mode"];};
  if(assignment.contains("history_cursor")) {
    const int target=assignment.at("history_cursor");
    if(target>=0 && target<static_cast<int>(entries.size()) && same(entries[target])) {history["cursor"]=target;state["history"][output]=history;return;}
  }
  if(cursor>=0 && cursor<static_cast<int>(entries.size()) && same(entries[cursor]))return;
  if(cursor+1<static_cast<int>(entries.size()))entries.erase(entries.begin()+cursor+1,entries.end());
  entries.push_back(entry);if(entries.size()>64)entries.erase(entries.begin());
  history["cursor"]=entries.size()-1;
  if(!state.contains("history"))state["history"]=Json::object();
  if(!state["history"].contains(output) && state["history"].size()>=64)state["history"].erase(state["history"].begin());
  state["history"][output]=history;
}
Json navigateHistory(const Json& state,const std::string& output,int direction) {
  if(direction!=1 && direction!=-1)throw std::runtime_error("History direction must be previous or next");
  const auto history=outputHistory(state,output);const auto& entries=history["entries"];
  for(int at=history.at("cursor").get<int>()+direction;at>=0 && at<static_cast<int>(entries.size());at+=direction) {
    std::error_code ec;if(!fs::is_regular_file(entries[at].at("path").get<std::string>(),ec))continue;
    auto entry=entries[at];entry["history_cursor"]=at;return entry;
  }
  throw std::runtime_error("No available wallpaper in that history direction on "+output);
}
}
