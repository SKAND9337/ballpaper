#include "layer_config.h"
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <unistd.h>
using namespace ballpaper;
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
int main() {
  std::string pattern = (fs::temp_directory_path() / "ballpaper-layer-test-XXXXXX").string();
  if (!mkdtemp(pattern.data())) return 1;
  setenv("XDG_CONFIG_HOME", pattern.c_str(), 1);
  int result = 0;
  try {
    require(loadLayerConfig().height == 100, "Missing config must preserve fullscreen default");
    require(loadLayerConfig().view == "slices", "Old config must retain Slices");
    LayerConfig c{.height=55, .position=25, .gap=12, .angle=-16, .radius=24, .borderWidth=3,
      .borderColor="#12abcd", .directory="/wallpapers with spaces", .view="hand"};
    saveLayerConfig(c); const auto loaded = loadLayerConfig();
    require(loaded.height == 55 && loaded.position == 25 && loaded.angle == -16 && loaded.radius == 24
      && loaded.borderColor == c.borderColor && loaded.directory == c.directory && loaded.view == "hand", "Settings did not round trip");
    require(loaded.layouts[2].height==100 && loaded.layouts[3].height==100,"Grid layouts inherited the Slices band");
    c.layouts[1].cardWidth=64;c.layouts[1].radius=32;
    c.layouts[5].angle=110;c.layouts[5].edge="left";c.layouts[6].gap=100;
    saveLayerConfig(c);const auto profiles=loadLayerConfig();
    require(profiles.layouts[1].cardWidth==64 && profiles.layouts[1].radius==32
      && profiles.layouts[5].angle==110 && profiles.layouts[5].edge=="left" && profiles.layouts[6].gap==100,
      "Per-layout controls did not round trip");
    require(profiles.radius==24 && profiles.gap==12 && profiles.layouts[4].cardWidth==32,"Changing one profile altered another");
    auto& fan=c.layouts[7];fan.fanSpread=270;fan.fanCount=9;fan.fanGap=6;
    fan.fanX=-20;fan.fanY=135;fan.fanOpening=15;c.view="fan";
    saveLayerConfig(c);const auto fanConfig=loadLayerConfig();
    require(fanConfig.view=="fan" && fanConfig.layouts[7].fanSpread==270 && fanConfig.layouts[7].fanCount==9
      && fanConfig.layouts[7].fanGap==6 && fanConfig.layouts[7].fanX==-20
      && fanConfig.layouts[7].fanY==135 && fanConfig.layouts[7].fanOpening==15,"Fan settings did not round trip");
    require(fanConfig.layouts[5].angle==110 && fanConfig.layouts[5].edge=="left","Fan settings changed Hand");
    auto legacy=Json::parse(std::ifstream(layerConfigPath()));
    legacy["layouts"]["fan"].erase("fan_spread_degrees");legacy["layouts"]["fan"].erase("fan_gap_px");
    legacy["layouts"]["fan"].erase("fan_opening_percent");
    legacy["layouts"]["fan"]["top_width_percent"]=0;legacy["layouts"]["fan"]["bottom_width_percent"]=0;
    legacy["layouts"]["fan"]["fan_radius_percent"]=100;legacy["layouts"]["fan"]["angle"]=0;
    writeState(layerConfigPath(),legacy);const auto migrated=loadLayerConfig().layouts[7];
    require(migrated.fanSpread==360 && migrated.fanGap==0 && migrated.fanOpening==0
      && migrated.fanX==-20 && migrated.fanY==135,"Legacy Fan did not become radial while retaining its focus");
    fan.fanSpread=0;bool invalidSpread=false;
    try {saveLayerConfig(c);}catch(...){invalidSpread=true;}
    require(invalidSpread,"Invisible radial fan accepted");fan.fanSpread=270;c.view="hand";
    c.layouts[0].transition="wipe";c.layouts[0].transitionDirection="up";c.layouts[0].transitionDuration=900;
    c.layouts[2].transition="instant";saveLayerConfig(c);
    const auto transitions=loadLayerConfig();
    require(transitions.layouts[0].transition=="wipe" && transitions.layouts[0].transitionDirection=="up"
      && transitions.layouts[0].transitionDuration==900 && transitions.layouts[2].transition=="instant"
      && transitions.layouts[3].transition=="global","Picker transitions did not stay independent");
    bool badView = false; c.view="unknown";
    try { saveLayerConfig(c); } catch (...) { badView=true; }
    require(badView && loadLayerConfig().view=="hand", "Invalid layout replaced saved settings");
    c.view="hand";
    bool rejected = false; c.height = std::numeric_limits<float>::quiet_NaN();
    try { saveLayerConfig(c); } catch (...) { rejected = true; }
    require(rejected && loadLayerConfig().height == 55, "Invalid save replaced working settings");
    std::ofstream(layerConfigPath()) << "{broken";
    rejected = false; try { loadLayerConfig(); } catch (...) { rejected = true; }
    require(rejected, "Broken config silently accepted");
    require(sliceDistance(0, 0, 200, 100, .3F, 20) < 0, "Centre missed");
    require(sliceDistance(110, 49, 200, 100, .3F, 0) < 0, "Slanted edge missed");
    require(sliceDistance(110, -49, 200, 100, .3F, 0) > 0, "Outside slanted edge selected");
    require(sliceDistance(99, 49, 200, 100, 0, 20) > 0, "Rounded cutout selected");
    require(sliceDistance(99, 49, 200, 100, 0, 0) < 0, "Straight corner missed");
    std::cout << "Layer settings persistence, validation and shape hit-testing passed\n";
  } catch (const std::exception& e) { std::cerr << e.what() << '\n'; result = 1; }
  fs::remove_all(pattern); return result;
}
