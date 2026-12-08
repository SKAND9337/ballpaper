#include "appearance.h"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
using namespace papers;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
int main() {
  std::string path = (fs::temp_directory_path() / "papers-appearance-XXXXXX").string();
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
    std::ofstream(appearancePath()) << "{\"background_opacity\":\"50\"}";
    bool rejected = false; try { loadAppearance(); } catch (...) { rejected = true; }
    require(rejected, "Wrong opacity type accepted");
    std::cout << "Appearance persistence and opacity validation passed\n";
  } catch (const std::exception& e) { std::cerr << e.what() << '\n'; result = 1; }
  fs::remove_all(path); return result;
}
