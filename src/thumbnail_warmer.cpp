#include "thumbnail_warmer.h"
#include "buckets.h"
#include "decoder.h"
#include "library.h"
#include <chrono>
#include <fstream>
#include <iostream>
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
std::vector<fs::path> layerThumbnailSources(const std::atomic_bool* alive) {
  const auto c=loadBuckets();
  const fs::path directory=c.contains("directory")?fs::path(c["directory"].get<std::string>()):defaultLibrary();
  std::set<std::string> seen;std::vector<fs::path> sources;
  for(const auto& id:layerBuckets(c))for(const auto& item:bucketItems(c,id,directory,alive)) {
    // Online previews are cached by their providers; videos use posters, not thumbnails.
    if(!item.path.starts_with('/') || isVideo(item.path) || !seen.insert(item.path).second)continue;
    sources.emplace_back(item.path);
  }
  return sources;
}
ThumbnailProgress buildLayerThumbnails(unsigned threads,ThumbnailPriority priority,const std::function<void(const ThumbnailProgress&)>& progress,
                                       const std::atomic_bool& alive,std::uintmax_t budget) {
  const auto sources=layerThumbnailSources(&alive);
  threads=workerCount(threads,sources.size());
  // Stay below the budget by one thumbnail per worker, so pruning never evicts what was just built.
  if(!budget)budget=thumbnailBudget;
  const std::uintmax_t headroom=std::uintmax_t(threads)*1024*1024,limit=budget>headroom?budget-headroom:0;
  std::atomic_uintmax_t used=thumbnailCacheBytes(layerThumbnailSize);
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
      lowerPriority(priority);
      for(auto at=next++;at<sources.size() && alive;at=next++) {
        if(used>=limit){full=true;break;}
        // Another process (the daemon or a second picker) may decode the same file at the same
        // time; the second rename simply replaces an identical thumbnail.
        try {
          const auto result=warmThumbnail(sources[at],layerThumbnailSize);
          if(result.created){++created;used+=result.bytes;}
          if(result.failed)++failed;
        }catch(const std::exception&){++failed;} // Such as bad_alloc; must not reach the jthread.
        ++done;report(false);
      }
    });
  }
  report(true);
  return snapshot();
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
