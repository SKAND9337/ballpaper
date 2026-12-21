#pragma once
#include "buckets.h"
#include "schedule.h"
#include <future>

namespace ballpaper {
// One schedule per exported image, independent of output count and desktop playback.
bool backgroundDue(const Json& rule,const Json& saved,long long now,int day,const std::string& session,bool unlocked);

class BackgroundSchedules {
public:
  BackgroundSchedules();
  ~BackgroundSchedules();
  void tick(const Json& schedules,const Json& buckets,const ScheduleContext& conditions,Json& state,long long now);
  Json advance(const std::string& target);
  Json status() const;
private:
  struct Screen {
    std::map<std::string,RotationSequence> sequences;
    std::future<Json> job;
    std::string rule,error,cadence;
    bool bucket=false;
    long long retryAt=0;
    bool next=false;
  };
  std::atomic_bool alive=true;
  std::string session;
  std::map<std::string,Screen> screens;
  std::future<std::optional<bool>> lockProbe;
  std::optional<bool> locked;
  long long nextProbe=0;
  void update(Screen& screen,const std::string& target,const Json& rule,const Json& buckets,
              const ScheduleContext& conditions,Json& state,long long now);
};
}
