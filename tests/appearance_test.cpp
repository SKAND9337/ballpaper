#include "appearance.h"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
using namespace ballpaper;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
int main() {
  std::string path = (fs::temp_directory_path() / "ballpaper-appearance-XXXXXX").string();
  if (!mkdtemp(path.data())) return 1;
  setenv("XDG_CONFIG_HOME", path.c_str(), 1);
  int result = 0;
  try {
    require(loadAppearance() == Appearance{}, "Missing settings must use glass defaults");
    saveAppearance({0, false}); require(loadAppearance() == Appearance{0, false}, "Transparent/flat settings lost");
    saveAppearance({100, true}); require(loadAppearance() == Appearance{100, true}, "Opaque/glass settings lost");
    for (const float opacity : {-1.0F, 101.0F, std::numeric_limits<float>::quiet_NaN()}) {
      bool rejected = false; try { saveAppearance({opacity, true}); } catch (...) { rejected = true; }
      require(rejected && loadAppearance().opacity == 100, "Invalid opacity replaced valid settings");
    }
    saveAppearance({75, true, 0, "desktop"});
    require(loadAppearance() == Appearance{75, true, 0, "desktop"}, "Desktop backdrop settings lost");
    saveAppearance({75, true, 100, "custom", "/custom image.png"});
    require(loadAppearance() == Appearance{75, true, 100, "custom", "/custom image.png"}, "Custom backdrop settings lost");
    for (const float frost : {-1.0F, 101.0F, std::numeric_limits<float>::quiet_NaN()}) {
      bool rejected = false; try { saveAppearance({75, true, frost}); } catch (...) { rejected = true; }
      require(rejected && loadAppearance().frosting == 100, "Invalid frosting replaced valid settings");
    }
    std::ofstream(appearancePath()) << "{}";
    require(loadAppearance() == Appearance{}, "Old settings must gain default frosting");
    std::ofstream(appearancePath()) << "{\"background_opacity\":\"50\"}";
    bool rejected = false; try { loadAppearance(); } catch (...) { rejected = true; }
    require(rejected, "Wrong opacity type accepted");
    std::ofstream(appearancePath()) << "{\"wallpaper_backdrop\":true}";
    require(loadAppearance().backdrop=="desktop" && loadAppearance().backdropPath.empty(),"Legacy image backdrop did not migrate to desktop source");
    std::ofstream(appearancePath()) << "{\"wallpaper_backdrop\":false}";
    require(loadAppearance().backdrop=="none","Legacy transparent panels did not migrate to None");
    rejected=false;try {saveAppearance({75,true,50,"selected"});}catch(...){rejected=true;}
    require(rejected,"Arbitrary library selection accepted as a backdrop mode");
    Json outputs=Json::array({{{"name","DP-1"},{"running",true},{"current",{{"path","/first.png"}}}},
      {{"name","DP-2"},{"running",true},{"current",{{"path","/second.png"}}},{"pending",{{"path","/loading.png"}}}}});
    require(desktopBackdropPath(outputs,"DP-2")=="/second.png","Backdrop ignored its display or used a pending wallpaper");
    require(desktopBackdropPath(outputs,"DP-3").empty() && desktopBackdropPath(outputs,"").empty(),"Unknown display chose an arbitrary wallpaper");
    outputs[1]["running"]=false;
    require(desktopBackdropPath(outputs,"DP-2").empty(),"Stopped wallpaper remained as app backdrop");
    std::cout << "Appearance persistence and opacity validation passed\n";
  } catch (const std::exception& e) { std::cerr << e.what() << '\n'; result = 1; }
  fs::remove_all(path); return result;
}
