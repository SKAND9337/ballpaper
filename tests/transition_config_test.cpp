#include "transition_config.h"
#include <cstdlib>
#include <fstream>
#include <iostream>
using namespace ballpaper;
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
int main() {
  std::string path = (fs::temp_directory_path() / "ballpaper-transitions-XXXXXX").string();
  if (!mkdtemp(path.data())) return 1;
  setenv("XDG_CONFIG_HOME", path.c_str(), 1);
  int result = 0;
  try {
    require(loadTransitionConfig() == TransitionConfig{}, "Missing config changed existing crossfade default");
    for (auto effect : transitionEffects) for (auto direction : transitionDirections) {
      TransitionConfig c{std::string(effect), std::string(direction), 1500, 500, 40, 1800};
      saveTransitionConfig(c); c.direction = effectiveTransitionDirection(effect, direction); require(loadTransitionConfig() == c, "Effect configuration did not round-trip");
    }
    // Old files used the shared horizontal default even for vertical-only effects.
    std::ofstream(transitionConfigPath()) << R"({"version":1,"effect":"vine-plait","direction":"left"})";
    require(loadTransitionConfig().direction == "down", "Legacy horizontal vine setting was not repaired");
    std::ofstream(transitionConfigPath()) << R"({"version":1,"effect":"workspace-transporter"})";
    require(loadTransitionConfig().direction == "up", "Transporter's native default was lost");
    require(loadTransitionConfig().revealStart == 70 && loadTransitionConfig().revealDuration == 900, "Legacy config lost gentle reveal defaults");
    require(effectiveTransitionDirection("workspace-melt", "down") == "down", "Vertical melt unavailable");
    require(effectiveTransitionDirection("workspace-tile-gravity", "up") == "down", "Gravity falsely advertises upward travel");
    for (auto direction : transitionDirections)
      require(effectiveTransitionDirection("workspace-transation-vhs-ripple", direction) == direction, "VHS must retain all four directions");
    const auto saved = loadTransitionConfig();
    for (const auto& invalid : {TransitionConfig{"unknown"}, TransitionConfig{"wipe", "diagonal"},
         TransitionConfig{"slide", "left", 0}, TransitionConfig{"slide", "left", 6000},
         TransitionConfig{"slide", "left", 300, 0}, TransitionConfig{"slide", "left", 300, 31000},
         TransitionConfig{"slide", "left", 300, 3000, -1, 900}, TransitionConfig{"slide", "left", 300, 3000, 101, 900},
         TransitionConfig{"slide", "left", 300, 3000, 70, 0}, TransitionConfig{"slide", "left", 300, 3000, 70, 5001}}) {
      bool rejected = false; try { saveTransitionConfig(invalid); } catch (...) { rejected = true; }
      require(rejected && loadTransitionConfig() == saved, "Invalid transition replaced saved settings");
    }
    std::ofstream(transitionConfigPath()) << R"({"version":2})";
    bool rejected = false; try { loadTransitionConfig(); } catch (...) { rejected = true; }
    require(rejected, "Unknown version accepted");
    std::cout << "Transition defaults, persistence and invalid settings passed\n";
  } catch (const std::exception& e) { std::cerr << e.what() << '\n'; result = 1; }
  fs::remove_all(path); return result;
}
