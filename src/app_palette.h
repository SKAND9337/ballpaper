#pragma once
#include "model.h"
#include <atomic>

namespace ballpaper {
struct AppPalette {
  unsigned primary=0xeac59b, onPrimary=0x202226, secondary=0xadbcd2, tertiary=0x92c8be;
  unsigned surface=0x15191f, onSurface=0xf3f0e8, muted=0x999fa6;
  unsigned sidebar=0x101319, container=0x20252c, elevated=0x222a34, hover=0x34383e;
  unsigned outline=0x444953, error=0xe49691, onError=0x202226;
  std::string mode="dark";
  bool operator==(const AppPalette&) const = default;
};
fs::path noctaliaAppPalettePath();
AppPalette loadNoctaliaAppPalette();
// Register only Ballpaper's input template; never select or export a shell palette.
void connectNoctaliaAppPalette(const std::atomic_bool* alive=nullptr);
class AppPaletteFollower {
public:
  bool refresh(const std::string& source);
  AppPalette palette;
  std::string status;
private:
  bool hasNoctalia=false;
};
}
