#pragma once
#include <algorithm>
#include <cmath>
namespace ballpaper {
struct CarouselSlice { float center, width; };
// Every slice uses the same continuous boundary map. Neighbours therefore share
// an edge (apart from the configured gap), even during reversal and wrapping.
inline CarouselSlice carouselSlice(double index, double position, float center, float small, float gap) {
  const auto boundary = [=](double x) {
    const double focus = x <= -.5 ? -.5 : x >= .5 ? .5 : std::sin(x * 3.141592653589793) * .5;
    return center + (small + gap) * x + small * 1.4 * focus;
  };
  const double left = boundary(index - .5 - position) + gap / 2;
  const double right = boundary(index + .5 - position) - gap / 2;
  return {static_cast<float>((left + right) / 2), static_cast<float>(right - left)};
}
// Auto-repeat is a browsing direction, not a queue of future wallpaper changes.
inline long long carouselRepeatTarget(double position, int direction) {
  return direction > 0 ? static_cast<long long>(std::floor(position + 1.25))
                       : static_cast<long long>(std::ceil(position - 1.25));
}
struct CarouselMotion {
  double position = 0, velocity = 0;
  void advance(double target, float milliseconds) {
    const double dt = std::clamp(milliseconds / 1000.0, 0.0, .05);
    constexpr double omega = 20;
    const double offset = position - target;
    const double impulse = velocity + omega * offset;
    const double decay = std::exp(-omega * dt);
    const double next = target + (offset + impulse * dt) * decay;
    // Bound travel during a burst of repeated keys while preserving deliberate individual taps.
    position += std::clamp(next - position, -12 * dt, 12 * dt);
    velocity = std::clamp((velocity - omega * impulse * dt) * decay, -12.0, 12.0);
    if (std::abs(target - position) < .0001 && std::abs(velocity) < .002) { position = target; velocity = 0; }
  }
  long long stopRepeating() {
    const auto target = static_cast<long long>(std::round(position));
    const double distance = target - position;
    // Brake within the nearest slot; don't coast past it and then reverse.
    velocity = velocity * distance > 0 ? std::copysign(std::min(std::abs(velocity), std::abs(distance) * 20), distance) : 0;
    return target;
  }
  bool moving(double target) const { return position != target || velocity != 0; }
};
}
