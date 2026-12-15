#pragma once
#include <gio/gio.h>
#include <atomic>
#include <functional>
#include <memory>
#include <string>

namespace ballpaper {
class WallpaperPortalBackend {
public:
  using Apply = std::function<unsigned(const std::string& uri, const std::string& app, const std::string& target,
                                       bool preview, const std::atomic_bool& alive)>;
  WallpaperPortalBackend(GDBusConnection* bus, Apply apply);
  ~WallpaperPortalBackend();
  WallpaperPortalBackend(const WallpaperPortalBackend&) = delete;
  WallpaperPortalBackend& operator=(const WallpaperPortalBackend&) = delete;
private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};
}
