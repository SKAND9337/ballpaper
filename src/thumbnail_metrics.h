#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>

namespace ballpaper {
// Worker-local measurements, merged once the worker stops. Durations are summed
// elapsed worker time, not CPU time; concurrent workers overlap.
struct ThumbnailMetrics {
  enum Stage { Lookup, Read, Decode, Resize, EncodeWrite, StageCount };
  std::array<double,StageCount> seconds{};
  // Detected from source bytes, not filenames: JPEG, PNG, WebP, other.
  std::array<std::uint64_t,4> formats{};
  // WebPGetFeatures format: unknown/mixed, lossy VP8, lossless VP8L.
  std::array<std::uint64_t,3> webpFormats{};
  std::array<double,3> webpDecodeSeconds{};
  std::uint64_t webpAlpha=0,webpAnimated=0;
  std::uint64_t sourceBytes=0,sourcePixels=0,maxSourcePixels=0,legacyHits=0,scaledJpeg=0,scaledWebp=0;
  void merge(const ThumbnailMetrics& other) {
    for(unsigned i=0;i<seconds.size();++i)seconds[i]+=other.seconds[i];
    for(unsigned i=0;i<formats.size();++i)formats[i]+=other.formats[i];
    for(unsigned i=0;i<webpFormats.size();++i){webpFormats[i]+=other.webpFormats[i];webpDecodeSeconds[i]+=other.webpDecodeSeconds[i];}
    webpAlpha+=other.webpAlpha;webpAnimated+=other.webpAnimated;
    sourceBytes+=other.sourceBytes;sourcePixels+=other.sourcePixels;
    maxSourcePixels=std::max(maxSourcePixels,other.maxSourcePixels);
    legacyHits+=other.legacyHits;scaledJpeg+=other.scaledJpeg;scaledWebp+=other.scaledWebp;
  }
};
class ThumbnailTimer {
public:
  ThumbnailTimer(ThumbnailMetrics* metrics,ThumbnailMetrics::Stage stage):metrics(metrics),stage(stage) {
    if(metrics)started=Clock::now();
  }
  ~ThumbnailTimer(){stop();}
  void stop() {
    if(metrics){metrics->seconds[stage]+=std::chrono::duration<double>(Clock::now()-started).count();metrics=nullptr;}
  }
  void change(ThumbnailMetrics::Stage next) {
    if(metrics){const auto now=Clock::now();metrics->seconds[stage]+=std::chrono::duration<double>(now-started).count();started=now;}
    stage=next;
  }
private:
  using Clock=std::chrono::steady_clock;
  ThumbnailMetrics* metrics;
  ThumbnailMetrics::Stage stage;
  Clock::time_point started{};
};
}
