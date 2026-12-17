#include "online_sources.h"
#include "settings.h"
namespace ballpaper {
fs::path onlineSourcesPath() { return settingsPath("online-sources.toml"); }
OnlineSources loadOnlineSources() {
  const auto data = readSettings(onlineSourcesPath());
  if (data.value("version", 1) != 1) throw std::runtime_error("Unsupported online source settings version");
  return {data.value("wallhaven", false), data.value("bing", false), data.value("youtube", false)};
}
void saveOnlineSources(const OnlineSources& sources) {
  writeSettings(onlineSourcesPath(), {{"version", 1}, {"wallhaven", sources.wallhaven}, {"bing", sources.bing},
    {"youtube", sources.youtube}});
}
}
