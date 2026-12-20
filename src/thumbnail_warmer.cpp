#include "thumbnail_warmer.h"
#include "buckets.h"
#include "decoder.h"
#include "library.h"
#include "layer_config.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <limits>
#include <syncstream>
#include <webp/decode.h>
#include <pthread.h>
#include <sched.h>
#include <set>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace ballpaper {
namespace {
std::set<std::string> layerBuckets(const Json& c) {
  std::set<std::string> ids{c.at("active_bucket").get<std::string>()};
  // Named locals: items() only refers to its object, which must outlive the loop.
  const auto outputs=c.value("outputs",Json::object());
  for(const auto& [output,id]:outputs.items())if(id.is_string())ids.insert(id.get<std::string>());
  if(c.value("workspace_wallpapers_enabled",false)) {
    const auto workspaces=c.value("workspaces",Json::object());
    for(const auto& [key,w]:workspaces.items())if(w.contains("bucket") && w["bucket"].is_string())ids.insert(w["bucket"].get<std::string>());
  }
  std::erase_if(ids,[&](const auto& id){return !c["buckets"].contains(id);});
  return ids;
}
// Decoding a large wallpaper can hold about 400–530 MB at once (source bytes, full-size RGBA
// and the resize), so each worker is given this much of the available memory.
constexpr std::uintmax_t workerMemory=600ULL*1024*1024;
std::uintmax_t availableMemory() {
  std::ifstream meminfo("/proc/meminfo");std::string key;std::uintmax_t kilobytes=0;std::string unit;
  while(meminfo>>key>>kilobytes>>unit)if(key=="MemAvailable:")return kilobytes*1024;
  return 0;
}
unsigned workerCount(unsigned requested,std::size_t sources) {
  if(!requested) {
    const unsigned cores=std::max(1U,std::thread::hardware_concurrency());
    requested=std::max(1U,cores-1); // Leave a core for the compositor and the picker.
    if(const auto memory=availableMemory())requested=std::clamp<unsigned>(memory/workerMemory,1,requested);
  }
  return std::min<unsigned>(requested,std::max<std::size_t>(1,sources));
}
void lowerPriority(ThumbnailPriority priority) {
  // Values from linux/ioprio.h. Both calls apply to the calling thread only.
  constexpr int whoProcess=1,classShift=13,bestEffort=2,idle=3;
  const auto tid=static_cast<id_t>(syscall(SYS_gettid));
  if(priority==ThumbnailPriority::Background) {
    sched_param none{};pthread_setschedparam(pthread_self(),SCHED_IDLE,&none);
    syscall(SYS_ioprio_set,whoProcess,0,idle<<classShift);
  } else {
    setpriority(PRIO_PROCESS,tid,10);
    syscall(SYS_ioprio_set,whoProcess,0,bestEffort<<classShift|7);
  }
}
}
std::vector<fs::path> layerThumbnailSources(const std::atomic_bool* alive,const fs::path& directoryOverride) {
  const auto c=loadBuckets();
  const fs::path savedDirectory=directoryOverride.empty() && !c.contains("directory")?loadLayerConfig().directory:std::string{};
  const auto directory=resolveLibraryDirectory(c,savedDirectory,directoryOverride);
  std::set<std::string> seen;std::vector<fs::path> sources;
  for(const auto& id:layerBuckets(c))for(const auto& item:bucketItems(c,id,directory,alive)) {
    // Online previews are cached by their providers; videos use posters, not thumbnails.
    if(!item.path.starts_with('/') || isVideo(item.path) || !seen.insert(item.path).second)continue;
    sources.emplace_back(item.path);
  }
  return sources;
}
ThumbnailProgress buildLayerThumbnails(unsigned threads,ThumbnailPriority priority,const std::function<void(const ThumbnailProgress&)>& progress,
                                       const std::atomic_bool& alive,std::uintmax_t budget,const fs::path& directory,ThumbnailPerformance* performance) {
  const auto started=std::chrono::steady_clock::now();
  if(performance){*performance={};performance->hardwareThreads=std::thread::hardware_concurrency();performance->availableMemoryBytes=availableMemory();}
  const auto sources=layerThumbnailSources(&alive,directory);
  threads=workerCount(threads,sources.size());
  if(!budget)budget=priority==ThumbnailPriority::Foreground?std::numeric_limits<std::uintmax_t>::max():thumbnailBudget;
  if(performance) {
    performance->scanSeconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count();
    performance->workers=threads;
    performance->writeLimitBytes=budget==std::numeric_limits<std::uintmax_t>::max()?0:budget;
  }
  ThumbnailWriteBudget writes(budget);
  std::atomic_size_t next=0,done=0,created=0,failed=0;std::atomic_bool full=false;std::mutex reporting;
  auto lastReport=std::chrono::steady_clock::now();
  const auto snapshot=[&]{return ThumbnailProgress{done,sources.size(),created,failed,full};};
  const auto report=[&](bool final) {
    if(!progress)return;
    std::unique_lock lock(reporting,std::defer_lock);
    if(final)lock.lock();else if(!lock.try_lock())return;
    const auto now=std::chrono::steady_clock::now();
    if(!final && now-lastReport<std::chrono::milliseconds(150))return;
    lastReport=now;progress(snapshot());
  };
  report(true);
  {
    std::vector<std::jthread> workers;
    for(unsigned i=0;i<threads;++i)workers.emplace_back([&] {
      ThumbnailMetrics metrics;
      lowerPriority(priority);
      const auto workerStarted=performance?std::chrono::steady_clock::now():std::chrono::steady_clock::time_point{};
      const auto cpuStarted=performance?thumbnailThreadCpuSeconds():-1;
      for(auto at=next++;at<sources.size() && alive && !full;at=next++) {
        try {
          const auto result=warmThumbnail(sources[at],layerThumbnailSize,writes,performance?&metrics:nullptr);
          if(result.full){full=true;break;}
          if(result.created)++created;
          if(result.failed)++failed;
        }catch(const std::exception&){++failed;} // Such as bad_alloc; must not reach the jthread.
        ++done;report(false);
      }
      if(performance) {
        const auto elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-workerStarted).count();
        const auto cpu=thumbnailThreadCpuSeconds();
        const bool valid=cpu>=0 && cpuStarted>=0;
        if(!valid)metrics.cpuTimeAvailable=false;
        std::lock_guard lock(reporting);
        performance->workerElapsedSeconds+=elapsed;
        if(valid)performance->workerCpuSeconds+=std::max(0.0,cpu-cpuStarted);
        performance->work.merge(metrics);
      }
    });
  }
  if(performance){performance->writtenBytes=writes.bytes();performance->wallSeconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count();}
  report(true);
  return snapshot();
}
Json thumbnailPerformanceEvent(const ThumbnailProgress& result,const ThumbnailPerformance& performance,bool cancelled,bool errored) {
  const auto& work=performance.work;
  const auto cpuValue=[&](double value){return work.cpuTimeAvailable?Json(value):Json(nullptr);};
  const int webpVersion=WebPGetDecoderVersion();
  return {{"event","thumbnail_cache_performance"},{"schema_version",1},{"trigger","manual"},
    {"finished_unix_ms",std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count()},
    {"status",errored?"error":cancelled?"cancelled":result.full?"write_limit":"completed"},
    {"tier_px",layerThumbnailSize},{"total",result.total},{"processed",result.done},{"created",result.created},
    {"cached",result.done-result.created-result.failed},{"failed",result.failed},{"legacy_hits",work.legacyHits},
    {"wall_seconds",performance.wallSeconds},{"scan_seconds",performance.scanSeconds},
    {"worker_cpu_time_available",work.cpuTimeAvailable},{"worker_cpu_clock","CLOCK_THREAD_CPUTIME_ID"},
    {"worker_cpu_total_seconds",cpuValue(performance.workerCpuSeconds)},
    {"worker_elapsed_total_seconds",performance.workerElapsedSeconds},
    {"worker_off_cpu_seconds",cpuValue(std::max(0.0,performance.workerElapsedSeconds-performance.workerCpuSeconds))},
    {"average_worker_cpu_cores",performance.wallSeconds>0?cpuValue(performance.workerCpuSeconds/performance.wallSeconds):Json(nullptr)},
    {"created_per_second",performance.wallSeconds>0?result.created/performance.wallSeconds:0},
    {"workers",performance.workers},{"hardware_threads",performance.hardwareThreads},
    {"available_memory_bytes",performance.availableMemoryBytes},{"requested_priority","nice_10_io_best_effort_7"},
    {"written_bytes",performance.writtenBytes},{"write_limit_bytes",performance.writeLimitBytes?Json(performance.writeLimitBytes):Json(nullptr)},
    {"source_bytes_read",work.sourceBytes},{"decoded_source_pixels",work.sourcePixels},{"largest_decoded_source_pixels",work.maxSourcePixels},
    {"source_reads_by_format",{{"jpeg",work.formats[0]},{"png",work.formats[1]},{"webp",work.formats[2]},{"other",work.formats[3]}}},
    {"scaled_jpeg_decodes",work.scaledJpeg},{"scaled_webp_decodes",work.scaledWebp},
    {"webp",{{"decoder_version",std::to_string(webpVersion>>16)+"."+std::to_string((webpVersion>>8)&255)+"."+std::to_string(webpVersion&255)},
      {"lossy",work.webpFormats[1]},{"lossless",work.webpFormats[2]},{"unknown",work.webpFormats[0]},
      {"with_alpha",work.webpAlpha},{"animated",work.webpAnimated},
      {"decode_worker_seconds",{{"lossy",work.webpDecodeSeconds[1]},{"lossless",work.webpDecodeSeconds[2]},{"unknown",work.webpDecodeSeconds[0]}}},
      {"decode_worker_cpu_seconds",{{"lossy",cpuValue(work.webpDecodeCpuSeconds[1])},{"lossless",cpuValue(work.webpDecodeCpuSeconds[2])},{"unknown",cpuValue(work.webpDecodeCpuSeconds[0])}}}}},
    {"worker_cpu_seconds",{{"cache_lookup",cpuValue(work.cpuSeconds[ThumbnailMetrics::Lookup])},{"source_read",cpuValue(work.cpuSeconds[ThumbnailMetrics::Read])},
      {"decode",cpuValue(work.cpuSeconds[ThumbnailMetrics::Decode])},{"resize",cpuValue(work.cpuSeconds[ThumbnailMetrics::Resize])},
      {"encode_and_write",cpuValue(work.cpuSeconds[ThumbnailMetrics::EncodeWrite])}}},
    {"worker_seconds",{{"cache_lookup",work.seconds[ThumbnailMetrics::Lookup]},{"source_read",work.seconds[ThumbnailMetrics::Read]},
      {"decode",work.seconds[ThumbnailMetrics::Decode]},{"resize",work.seconds[ThumbnailMetrics::Resize]},
      {"encode_and_write",work.seconds[ThumbnailMetrics::EncodeWrite]}}}};
}
void logThumbnailPerformance(const Json& event) {
  std::osyncstream(std::cerr)<<"ballpaper: "<<event.dump()<<'\n';
  try {writeFileAtomic(statePath().parent_path()/"thumbnail-cache-performance.json",event.dump(2)+"\n");}
  catch(const std::exception& e){std::osyncstream(std::cerr)<<"ballpaper: Could not save thumbnail performance report: "<<e.what()<<'\n';}
}
ThumbnailWarmer::ThumbnailWarmer() : thread([this](std::stop_token stop) { run(stop); }) {}
void ThumbnailWarmer::run(std::stop_token stop) {
  // wait_for with a stop token wakes as soon as the jthread is asked to stop.
  const auto pause=[&](std::chrono::seconds time){std::unique_lock lock(mutex);wake.wait_for(lock,stop,time,[]{return false;});return !stop.stop_requested();};
  lowerPriority(ThumbnailPriority::Background); // The library scan runs on this thread.
  std::atomic_bool alive=true;
  const std::stop_callback cancel(stop,[&alive]{alive=false;}); // Also interrupts the library scan.
  if(!pause(std::chrono::seconds(10)))return;
  do {
    try {
      if(librarySortOrder()!="random")continue;
      const auto result=buildLayerThumbnails(1,ThumbnailPriority::Background,{},alive);
      if(result.created)std::cerr<<"ballpaperd: Prepared "<<result.created<<" layer thumbnails for random order\n";
    }catch(const std::exception& e){std::cerr<<"ballpaperd: Thumbnail warm-up skipped: "<<e.what()<<'\n';}
  } while(pause(std::chrono::seconds(120)));
}
}
