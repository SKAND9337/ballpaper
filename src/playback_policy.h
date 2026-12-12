#pragma once
#include "schedule.h"
namespace ballpaper {
Json defaultPlaybackPolicy();
Json loadPlaybackPolicy();
void savePlaybackPolicy(const Json& config);
void validatePlaybackPolicy(const Json& config);
Json effectivePlayback(const Json& assignments,const ScheduleContext& power,const Json& policy);
}
