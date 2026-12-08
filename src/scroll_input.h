#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace ballpaper {
// Accumulate high-resolution wheel fractions without mixing gestures/directions.
struct ScrollInput {
  double remainder=0;
  std::uint32_t gesture=0,time=0,source=0;
  int take(double lines,std::uint32_t serial,std::uint32_t timestamp,std::uint32_t inputSource=0) {
    if(!std::isfinite(lines) || lines==0)return 0;
    if(inputSource!=source || serial!=gesture || timestamp-time>250 || remainder*lines<0)remainder=0;
    source=inputSource;gesture=serial;time=timestamp;remainder+=lines;
    const int steps=static_cast<int>(std::clamp(std::trunc(remainder),-3.0,3.0));
    remainder-=steps;
    // A burst is a short scroll, not seconds of queued movement.
    remainder=std::fmod(remainder,1.0);return steps;
  }
};
}
