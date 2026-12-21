#include "background_schedule.h"
#include "background_targets.h"
#include "layer_config.h"
#include <gio/gio.h>
#include <fstream>

namespace ballpaper {
namespace {
std::optional<bool> sessionLocked() {
  g_autoptr(GDBusConnection) bus=g_bus_get_sync(G_BUS_TYPE_SYSTEM,nullptr,nullptr);
  if(!bus)return {};
  g_autoptr(GVariant) reply=g_dbus_connection_call_sync(bus,"org.freedesktop.login1",
    "/org/freedesktop/login1/session/auto","org.freedesktop.DBus.Properties","Get",
    g_variant_new("(ss)","org.freedesktop.login1.Session","LockedHint"),G_VARIANT_TYPE("(v)"),
    G_DBUS_CALL_FLAGS_NONE,1500,nullptr,nullptr);
  if(!reply)return {};
  g_autoptr(GVariant) value=nullptr;
  g_variant_get(reply,"(v)",&value);
  if(!g_variant_is_of_type(value,G_VARIANT_TYPE_BOOLEAN))return {};
  return bool(g_variant_get_boolean(value));
}
bool allowed(const Json& entry) {
  return entry.value("enabled",false) && entry.value("automatic",false) && entry.value("updates_ready",true);
}
}
bool backgroundDue(const Json& rule,const Json& saved,long long now,int day,const std::string& session,bool unlocked) {
  if(saved.value("rule",Json())!=rule)return true;
  if(!rule.contains("bucket"))return false;
  const auto cadence=rule.value("cadence","");
  if(cadence=="unlock")return unlocked;
  if(cadence=="session")return saved.value("session","")!=session;
  if(cadence=="daily")return saved.value("day",-1)!=day;
  const auto seconds=rule.value("interval_seconds",0);
  const auto last=saved.value("changed_at",0LL);
  return seconds>0 && (now<last || now-last>=seconds);
}
BackgroundSchedules::BackgroundSchedules() {
  screens.try_emplace("lockscreen");
  screens.try_emplace("greeter");
  std::string boot;
  std::ifstream("/proc/sys/kernel/random/boot_id")>>boot;
  const auto id=std::getenv("XDG_SESSION_ID");
  session=boot+":"+(id && *id?std::string(id):std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
}
BackgroundSchedules::~BackgroundSchedules() {
  alive=false;
  // Workers use their own screen's sequence until they return.
  for(auto& [target,screen]:screens)if(screen.job.valid())screen.job.wait();
}
Json BackgroundSchedules::status() const {
  auto result=Json::object();
  for(const auto& [target,screen]:screens)
    result[target]={{"schedule_rule",screen.rule},{"bucket",screen.bucket},{"cadence",screen.cadence},
                    {"error",screen.error},{"pending",screen.job.valid()}};
  result["lockscreen"]["lock_hint_available"]=locked.has_value();
  return result;
}
Json BackgroundSchedules::advance(const std::string& target) {
  if(!screens.contains(target))return failure("Choose lockscreen or greeter");
  auto& screen=screens.at(target);
  if(!screen.bucket)return failure("No active screen bucket rule");
  screen.next=true;screen.retryAt=0;
  return {{"ok",true},{"queued",true}};
}
void BackgroundSchedules::tick(const Json& schedules,const Json& buckets,const ScheduleContext& conditions,Json& state,long long now) {
  Json entries;
  std::string error;
  try{entries=backgroundTargetsStatus();}catch(const std::exception& e){error=e.what();}
  for(auto& [target,screen]:screens) {
    try {
      if(screen.job.valid()) {
        if(screen.job.wait_for(std::chrono::seconds(0))!=std::future_status::ready)continue;
        state["backgrounds"][target]=screen.job.get();
        writeState(statePath(),state);
        screen.error.clear();
      }
      Json rule=Json::object();
      if(error.empty() && allowed(entries.at(target)))rule=matchingSchedule(schedules,conditions,"",target);
      if(screen.rule!=rule.value("id","")) {
        screen.next=false;screen.retryAt=0;screen.error.clear();
      }
      screen.rule=rule.value("id","");
      screen.bucket=rule.contains("bucket");
      screen.cadence=rule.value("cadence","");
      if(rule.empty()) {
        screen.next=false;screen.error=error;screen.retryAt=0;
        if(state.contains("backgrounds") && state["backgrounds"].contains(target) && state["backgrounds"][target].erase("rule"))
          writeState(statePath(),state);
        continue;
      }
      update(screen,target,rule,buckets,conditions,state,now);
    }catch(const std::exception& e){screen.error=e.what();screen.retryAt=now+10;}
  }
}
void BackgroundSchedules::update(Screen& screen,const std::string& target,const Json& rule,const Json& buckets,
                                 const ScheduleContext& conditions,Json& state,long long now) {
  const int day=conditions.local.tm_year*366+conditions.local.tm_yday;
  const auto saved=state.value("backgrounds",Json::object()).value(target,Json::object());
  bool unlocked=false;
  if(screen.cadence=="unlock") {
    if(lockProbe.valid() && lockProbe.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
      const auto hint=lockProbe.get();
      unlocked=locked.value_or(false) && hint && !*hint;
      locked=hint;
      if(!hint)nextProbe=now+30;
    }
    if(!lockProbe.valid() && now>=nextProbe) {
      lockProbe=std::async(std::launch::async,sessionLocked);
      nextProbe=now+1;
    }
  }
  if(now<screen.retryAt || (!screen.next && !backgroundDue(rule,saved,now,day,session,unlocked)))return;
  const auto id=rule.value("bucket","");
  if(!id.empty() && (!buckets.at("buckets").contains(id) || buckets.at("buckets").at(id).value("reserved_for","")!=target))
    throw std::runtime_error("Reserve the rule's bucket for this screen in Buckets.");
  screen.next=false;
  screen.job=std::async(std::launch::async,[this,&screen,rule,target,id,buckets,saved,now,day,conditions]{
    std::string path=rule.value("path","");
    if(!id.empty()) {
      const auto directory=resolveLibraryDirectory(buckets,loadLayerConfig().directory);
      const auto items=bucketItems(buckets,id,directory,&alive);
      if(items.empty())throw std::runtime_error("No available images in the reserved bucket.");
      path=screen.sequences[id].next(items,buckets.at("buckets").at(id).at("order"),saved.value("path",""));
    }
    // Scanning and decoding can outlive a change to consent, rules or membership.
    const auto result=setBackgroundImage(path,target,alive,true,[&]{
      if(!allowed(backgroundTargetsStatus().at(target)) || matchingSchedule(loadSchedules(),conditions,"",target)!=rule ||
         (!id.empty() && loadBuckets().at("buckets").at(id)!=buckets.at("buckets").at(id)))
        throw std::runtime_error("Screen settings changed during export.");
    });
    if(!result.value("published",true))throw std::runtime_error("Allow login image updates in Setup.");
    return Json{{"rule",rule},{"path",path},{"changed_at",now},{"day",day},{"session",session}};
  });
}
}
