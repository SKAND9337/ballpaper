#pragma once
#include "model.h"
namespace ballpaper {
// Online sources are opt-in. Kept out of appearance.toml so a look pack cannot turn them on.
struct OnlineSources {
  bool wallhaven = false, bing = false, youtube = false;
  bool enabled(const std::string& provider) const {
    return provider == "Wallhaven" ? wallhaven : provider == "Bing" ? bing : provider == "YouTube" && youtube;
  }
  bool operator==(const OnlineSources&) const = default;
};
fs::path onlineSourcesPath();
OnlineSources loadOnlineSources();
void saveOnlineSources(const OnlineSources& sources);
}
