#include "carousel.h"
#include <iostream>
#include <stdexcept>
using namespace ballpaper;
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
int main() {
  try {
    // Verify the geometric invariant over fractional motion, gaps, and wrap-sized indices.
    for (float gap : {0.0F, 4.123F, 80.0F}) {
      for (int frame = -1200; frame <= 1200; ++frame) {
        const double position = frame / 120.0;
        auto previous = carouselSlice(std::floor(position) - 4, position, 960, 310, gap);
        for (int k = -3; k <= 4; ++k) {
          const auto current = carouselSlice(std::floor(position) + k, position, 960, 310, gap);
          const float space = current.center - current.width / 2 - previous.center - previous.width / 2;
          require(std::abs(space - gap) < .001, "Transient gap/overlap between neighbouring slices");
          require(current.width >= 309.999F && current.width <= 744.001F, "Expansion exceeded its envelope");
          previous = current;
        }
      }
    }
    for (double index : {-100000.0, -1.0, 0.0, 1.0, 100000.0}) {
      const auto selected = carouselSlice(index, index, 960, 310, 4);
      require(selected.center == 960 && std::abs(selected.width - 744) < .001, "Resting selection is not centred");
    }
    CarouselMotion oneFrame, twoFrames;
    oneFrame.advance(1, 1000.0F/60);
    twoFrames.advance(1, 1000.0F/120); twoFrames.advance(1, 1000.0F/120);
    require(std::abs(oneFrame.position - twoFrames.position) < 1e-7, "Motion depends on refresh rate");
    require(oneFrame.position > 0 && oneFrame.position < .1, "Selection snapped on first frame");
    CarouselMotion motion;
    double target = 0;
    for (int frame = 0; frame < 1800; ++frame) {
      if (frame < 300 && frame % 4 == 0) ++target;
      if (frame >= 300 && frame < 600 && frame % 4 == 0) --target;
      const double old = motion.position;
      motion.advance(target, 1000.0F/120);
      require(std::abs(motion.position - old) <= .100001, "Rapid input teleported the carousel");
    }
    require(!motion.moving(target) && motion.position == 0, "Reversal did not settle at the requested item");
    for (int direction : {-1, 1}) for (int rate : {15, 30, 60, 120}) {
      CarouselMotion held;
      long long destination = direction;
      for (int frame = 0; frame < 600; ++frame) {
        if (frame % (120 / rate) == 0) destination = carouselRepeatTarget(held.position, direction);
        require(std::abs(destination - held.position) <= 1.250001, "Held repeats accumulated a backlog");
        held.advance(destination, 1000.0F/120);
      }
      require(std::abs(held.position) > 5, "Holding an arrow did not continue browsing");
      const double release = held.position;
      destination = held.stopRepeating();
      require(std::abs(destination - release) <= .5, "Release selected a distant wallpaper");
      for (int frame = 0; frame < 72; ++frame) {
        held.advance(destination, 1000.0F/120);
        require(held.position >= std::min(release, double(destination)) - .000001 &&
                held.position <= std::max(release, double(destination)) + .000001, "Release overshot the nearest slice");
      }
      require(!held.moving(destination), "Held arrow did not settle promptly after release");
    }
    std::cout << "Continuous boundaries, centred selection, refresh rate independence and rapid reversal passed\n";
  } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
