#include "layer_config.h"
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <unistd.h>
using namespace papers;
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
int main() {
  std::string pattern = (fs::temp_directory_path() / "papers-layer-test-XXXXXX").string();
  if (!mkdtemp(pattern.data())) return 1;
  setenv("XDG_CONFIG_HOME", pattern.c_str(), 1);
  int result = 0;
  try {
    require(loadLayerConfig().height == 100, "Missing config must preserve fullscreen default");
    LayerConfig c{.height=55, .position=25, .gap=12, .angle=-16, .radius=24, .borderWidth=3,
      .borderColor="#12abcd", .directory="/wallpapers with spaces"};
    saveLayerConfig(c); const auto loaded = loadLayerConfig();
    require(loaded.height == 55 && loaded.position == 25 && loaded.angle == -16 && loaded.radius == 24
      && loaded.borderColor == c.borderColor && loaded.directory == c.directory, "Settings did not round trip");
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
