#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <time.h>

namespace ballpaper {
// CPU time for the calling thread only, excluding time it is not scheduled.
// A failed clock read must not masquerade as zero CPU usage.
inline double thumbnailThreadCpuSeconds() noexcept {
  timespec value{};
  return clock_gettime(CLOCK_THREAD_CPUTIME_ID,&value)==0?value.tv_sec+value.tv_nsec/1e9:-1;
}
// Worker-local measurements, merged once the worker stops. Elapsed durations
// overlap across concurrent workers; cpuSeconds records actual execution time.
struct ThumbnailMetrics {
  enum Stage { Lookup, Read, Decode, Resize, EncodeWrite, StageCount };
  std::array<double,StageCount> seconds{};
  std::array<double,StageCount> cpuSeconds{};
  bool cpuTimeAvailable=true;
  // Detected from source bytes, not filenames: JPEG, PNG, WebP, other.
  std::array<std::uint64_t,4> formats{};
  // WebPGetFeatures format: unknown/mixed, lossy VP8, lossless VP8L.
  std::array<std::uint64_t,3> webpFormats{};
  std::array<double,3> webpDecodeSeconds{};
  std::array<double,3> webpDecodeCpuSeconds{};
  std::uint64_t webpAlpha=0,webpAnimated=0;
  std::uint64_t sourceBytes=0,sourcePixels=0,maxSourcePixels=0,legacyHits=0,scaledJpeg=0,scaledWebp=0;
  void merge(const ThumbnailMetrics& other) {
    for(unsigned i=0;i<seconds.size();++i){seconds[i]+=other.seconds[i];cpuSeconds[i]+=other.cpuSeconds[i];}
    cpuTimeAvailable=cpuTimeAvailable && other.cpuTimeAvailable;
    for(unsigned i=0;i<formats.size();++i)formats[i]+=other.formats[i];
    for(unsigned i=0;i<webpFormats.size();++i){
      webpFormats[i]+=other.webpFormats[i];webpDecodeSeconds[i]+=other.webpDecodeSeconds[i];
      webpDecodeCpuSeconds[i]+=other.webpDecodeCpuSeconds[i];
    }
    webpAlpha+=other.webpAlpha;webpAnimated+=other.webpAnimated;
    sourceBytes+=other.sourceBytes;sourcePixels+=other.sourcePixels;
    maxSourcePixels=std::max(maxSourcePixels,other.maxSourcePixels);
    legacyHits+=other.legacyHits;scaledJpeg+=other.scaledJpeg;scaledWebp+=other.scaledWebp;
  }
};
class ThumbnailTimer {
public:
  ThumbnailTimer(ThumbnailMetrics* metrics,ThumbnailMetrics::Stage stage):metrics(metrics),stage(stage) {
    if(metrics){started=Clock::now();cpuStarted=thumbnailThreadCpuSeconds();}
  }
  ~ThumbnailTimer(){stop();}
  void stop() {
    if(metrics){record();metrics=nullptr;}
  }
  void change(ThumbnailMetrics::Stage next) {
    if(metrics)record();
    stage=next;
  }
private:
  using Clock=std::chrono::steady_clock;
  ThumbnailMetrics* metrics;
  ThumbnailMetrics::Stage stage;
  Clock::time_point started{};
  double cpuStarted=-1;
  void record() {
    const auto now=Clock::now();const auto cpu=thumbnailThreadCpuSeconds();
    metrics->seconds[stage]+=std::chrono::duration<double>(now-started).count();
    if(cpu>=0 && cpuStarted>=0)metrics->cpuSeconds[stage]+=std::max(0.0,cpu-cpuStarted);
    else metrics->cpuTimeAvailable=false;
    started=now;cpuStarted=cpu;
  }
};
}
