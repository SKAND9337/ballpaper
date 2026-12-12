#pragma once
#include "model.h"
#include <ctime>
#include <optional>
namespace ballpaper {
struct ScheduleContext {
  std::tm local{};
  std::vector<std::string> outputs;
  std::optional<int> battery, sunrise, sunset;
  std::optional<bool> externalPower;
  std::string weather;
};
void validateScheduleCondition(const Json& condition);
bool matchesSchedule(const Json& condition,const ScheduleContext& context);
Json defaultSchedules();
void validateSchedules(const Json& config);
Json loadSchedules();
void saveSchedules(const Json& config);
Json matchingSchedule(const Json& config,const ScheduleContext& context,const std::string& output);
ScheduleContext scheduleContext(const Json& config,const std::vector<std::string>& outputs,
                                std::time_t now=std::time(nullptr),const fs::path& powerRoot="/sys/class/power_supply");
// Local minute of sunrise/sunset. Polar day/night returns no crossing.
std::optional<int> solarMinute(const std::tm& date,double latitude,double longitude,bool sunrise);
}
