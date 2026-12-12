#pragma once
#include "model.h"
namespace ballpaper {
// History is committed only after a successful presentation. Playback changes,
// restored assignments and failed loads do not create navigation entries.
void recordHistory(Json& state, const std::string& output, const Json& assignment, long long timestamp);
Json navigateHistory(const Json& state, const std::string& output, int direction);
Json outputHistory(const Json& state, const std::string& output);
void validateHistory(const Json& state);
}
