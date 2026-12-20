#pragma once
#include "model.h"
#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

namespace ballpaper {
// Card layouts (Collection, Carousel, Ring, Hand, Fan…) request 1024 px thumbnails.
constexpr int layerThumbnailSize = 1024;
// Local still images in every bucket the --layer picker can open, without duplicates.
std::vector<fs::path> layerThumbnailSources(const std::atomic_bool* alive = nullptr,
                                          const fs::path& directoryOverride = {});
struct ThumbnailProgress {
  std::size_t done = 0, total = 0, created = 0, failed = 0;
  // Stopped before the end because more thumbnails would evict ones already cached.
  bool full = false;
};
// Background: idle CPU and I/O priority, for the daemon. Foreground: lowered priority, so an
// open picker stays responsive while every core works.
enum class ThumbnailPriority { Background, Foreground };
// Fills the cache for the layer. threads 0 uses every core but one, limited by available memory.
// progress runs on worker threads, at most every 150 ms and once at the end. Returns early when
// alive becomes false, or when the next thumbnail would exceed `budget` (no eviction).
// directory overrides the saved folder, as with the picker's --directory option.
ThumbnailProgress buildLayerThumbnails(unsigned threads, ThumbnailPriority priority,
                                       const std::function<void(const ThumbnailProgress&)>& progress,
                                       const std::atomic_bool& alive, std::uintmax_t budget = 0,
                                       const fs::path& directory = {});
// While the Library sort is Random, the --layer picker opens on different wallpapers every
// time, so most of them would miss the thumbnail cache and decode from full size (PNGs take
// hundreds of milliseconds each). This fills the cache for the layer's buckets in the background.
class ThumbnailWarmer {
public:
  ThumbnailWarmer();
  ThumbnailWarmer(const ThumbnailWarmer&) = delete;
  ThumbnailWarmer& operator=(const ThumbnailWarmer&) = delete;
private:
  void run(std::stop_token stop);
  std::mutex mutex;
  std::condition_variable_any wake;
  // Last, so it stops and joins (on destruction) before the members it uses are destroyed.
  std::jthread thread;
};
}
