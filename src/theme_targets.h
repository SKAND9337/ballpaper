#pragma once
#include "theme.h"
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

namespace ballpaper {
struct ThemeSettings {
  std::vector<std::string> targets{"ballpaper"};
  bool followWallpaper = false;
  std::string style = "m3-tonal-spot";
  bool noctaliaSavedPalettes = false;
  bool operator==(const ThemeSettings&) const = default;
};
fs::path themeSettingsPath();
ThemeSettings loadThemeSettings();
void saveThemeSettings(const ThemeSettings& settings);
Json themeSettingsJson(const ThemeSettings& settings);
Json noctaliaPalette(const Json& palette);
fs::path noctaliaPalettePath();
// Exports all enabled targets; failure of one target does not prevent the others.
void applyThemeTargets(const Json& palette, const std::vector<std::string>& targets,
                       const std::atomic_bool* alive = nullptr);

// Called only for successful explicit wallpaper assignments, never picker previews/restores.
class ThemeFollower {
public:
  ThemeFollower();
  ~ThemeFollower();
  void applied(const fs::path& wallpaper, std::uint64_t requestId);
  Json status() const;
private:
  struct Job { fs::path wallpaper; ThemeSettings settings; std::shared_ptr<std::atomic_bool> alive; };
  mutable std::mutex mutex;
  std::condition_variable wake;
  std::optional<Job> queued;
  std::shared_ptr<std::atomic_bool> active;
  std::uint64_t latestRequest = 0;
  bool stopping = false, busy = false;
  std::string lastWallpaper, error;
  std::thread worker;
  void run();
};
}
