#include "thumbnail_warmer.h"
#include "buckets.h"
#include "decoder.h"
#include "layer_config.h"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <set>
#include <sys/wait.h>
#include <unistd.h>
#include <webp/encode.h>
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb/stb_image_write.h>
using namespace ballpaper;
void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
void png(const fs::path& path,int width) {
  std::vector<std::uint8_t> rgb(std::size_t(width)*8*3,0x40);
  check(stbi_write_png(path.c_str(),width,8,3,rgb.data(),width*3),"Cannot write PNG fixture");
}
std::set<std::string> names(const std::vector<fs::path>& paths) {
  std::set<std::string> result;for(const auto& path:paths)result.insert(path.filename());return result;
}
void concurrentWarmers(const fs::path& a,const fs::path& b,std::uintmax_t budget) {
  int gate[2];check(pipe(gate)==0,"Cannot create worker gate");
  std::vector<pid_t> children;
  for(const auto& source:{a,b}) {
    const auto child=fork();check(child>=0,"Cannot start warmer process");
    if(!child) {
      close(gate[1]);char ready;
      if(read(gate[0],&ready,1)!=1)_exit(3);
      close(gate[0]);
      try {
        const auto result=warmThumbnail(source,layerThumbnailSize,budget);
        _exit(result.created?0:result.full?1:2);
      }catch(...){_exit(3);}
    }
    children.push_back(child);
  }
  close(gate[0]);check(write(gate[1],"go",2)==2,"Cannot release warmer processes");close(gate[1]);
  unsigned created=0,full=0;
  for(const auto child:children) {
    int status=0;check(waitpid(child,&status,0)==child,"Cannot wait for warmer process");
    if(WIFEXITED(status)){created+=WEXITSTATUS(status)==0;full+=WEXITSTATUS(status)==1;}
  }
  check(created==2 && full==0,"Independent runs should have independent write allowances");
  check(thumbnailCacheBytes(layerThumbnailSize)<=budget*2,"Concurrent processes exceeded their write allowances");
}
int main() {
  char pattern[]="/tmp/ballpaper-thumbnail-warmer-XXXXXX";const fs::path root=mkdtemp(pattern);
  try {
    // Sleeping advances elapsed time, not this thread's CPU clock. This catches
    // accidentally reporting a steady/process clock as worker execution time.
    ThumbnailMetrics waiting;
    {
      ThumbnailTimer timer(&waiting,ThumbnailMetrics::Read);
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      timer.change(ThumbnailMetrics::Decode);
    }
    check(waiting.cpuTimeAvailable && waiting.seconds[ThumbnailMetrics::Read]>=0.045
      && waiting.cpuSeconds[ThumbnailMetrics::Read]<0.020,"Waiting was charged as CPU execution");
    ThumbnailPerformance unavailable;unavailable.work.cpuTimeAvailable=false;
    const auto unavailableEvent=thumbnailPerformanceEvent({},unavailable);
    check(unavailableEvent["worker_cpu_total_seconds"].is_null() && unavailableEvent["worker_off_cpu_seconds"].is_null()
      && unavailableEvent["average_worker_cpu_cores"].is_null() && unavailableEvent["worker_cpu_seconds"]["decode"].is_null()
      && unavailableEvent["webp"]["decode_worker_cpu_seconds"]["lossy"].is_null(),"Unavailable CPU time was reported as zero");
    for(const auto* variable:{"XDG_CONFIG_HOME","XDG_STATE_HOME","XDG_CACHE_HOME"})setenv(variable,(root/variable).c_str(),1);
    for(const auto* folder:{"library","display","workspace","saved","override"})fs::create_directories(root/folder);
    png(root/"saved/saved.png",16);png(root/"override/override.png",16);
    LayerConfig layer;layer.directory=(root/"saved").string();saveLayerConfig(layer);
    check(names(layerThumbnailSources())==std::set<std::string>{"saved.png"},"Saved layer folder was not warmed");
    check(names(layerThumbnailSources(nullptr,root/"override"))==std::set<std::string>{"override.png"},"Launch folder did not override saved layer folder");
    check(resolveLibraryDirectory(Json::object(),{})==defaultLibrary(),"Missing saved folders lost the default library");
    png(root/"library/a.png",16);png(root/"library/b.png",16);
    png(root/"display/c.png",16);png(root/"workspace/d.png",16);
    std::ofstream(root/"workspace/e.mp4")<<"not decoded";
    editBuckets([&](Json& c) {
      c["directory"]=(root/"library").string();
      c["buckets"]["display"]={{"name","Display"},{"members",Json::array()},{"interval_seconds",0},{"order","shuffle"},
        {"folders",{(root/"display").string()}}};
      // a.png is also in All wallpapers: it must be listed once.
      c["buckets"]["workspace"]={{"name","Workspace"},{"members",{(root/"library/a.png").string()}},{"interval_seconds",0},
        {"order","shuffle"},{"folders",{(root/"workspace").string()}}};
      c["outputs"]={{"DP-1","display"}};
      c["workspace_wallpapers_enabled"]=true;
      c["workspaces"]={{Json::array({"name","1"}).dump(),{{"bucket","workspace"}}}};
    });
    // Outputs and workspaces add their buckets; duplicates and videos are left out.
    const auto sources=layerThumbnailSources();
    check(sources.size()==4 && names(sources)==std::set<std::string>{"a.png","b.png","c.png","d.png"},"Layer sources were wrong");
    check(std::ranges::all_of(sources,[](const auto& path){return path.is_absolute();}),"Layer sources must be local paths");
    check(names(layerThumbnailSources(nullptr,root/"override"))==std::set<std::string>{"override.png","a.png","c.png","d.png"},"Launch folder did not override bucket folder");

    std::atomic_bool alive=true;
    ThumbnailPerformance performance;
    auto built=buildLayerThumbnails(2,ThumbnailPriority::Foreground,{},alive,0,{},&performance);
    check(built.total==4 && built.done==4 && built.created==4 && !built.failed && !built.full,"Build did not create every thumbnail");
    auto event=thumbnailPerformanceEvent(built,performance);
    std::uintmax_t sourceBytes=0;for(const auto& source:sources)sourceBytes+=fs::file_size(source);
    check(event["status"]=="completed" && event["write_limit_bytes"].is_null(),"Manual build retained a write cap");
    check(event["source_bytes_read"]==sourceBytes && event["source_reads_by_format"]["png"]==4,"Cold report lost source reads");
    check(event["decoded_source_pixels"]==4*16*8 && event["largest_decoded_source_pixels"]==16*8,"Incorrect source pixel counts");
    check(event["workers"]==2 && event["written_bytes"]==thumbnailCacheBytes(layerThumbnailSize),"Incorrect worker count or write accounting");
    check(performance.wallSeconds>=performance.scanSeconds && performance.work.seconds[ThumbnailMetrics::Decode]>0
      && performance.work.seconds[ThumbnailMetrics::EncodeWrite]>0,"Cold report omitted stage timings");
    check(event["worker_cpu_time_available"]==true && performance.workerCpuSeconds>0 && performance.workerElapsedSeconds>0
      && event["average_worker_cpu_cores"]==performance.workerCpuSeconds/performance.wallSeconds,
      "Worker execution time was not aggregated into the report");
    check(performance.work.cpuSeconds[ThumbnailMetrics::Decode]>0 && performance.work.cpuSeconds[ThumbnailMetrics::EncodeWrite]>0,
      "Cold report omitted stage CPU timings");
    logThumbnailPerformance(event);
    const auto savedReport=[] {std::ifstream input(statePath().parent_path()/"thumbnail-cache-performance.json");return Json::parse(input);};
    check(savedReport()==event,"Manual report was not saved intact");
    built=buildLayerThumbnails(2,ThumbnailPriority::Foreground,{},alive,0,{},&performance);
    check(built.done==4 && !built.created,"Cached thumbnails were rebuilt");
    event=thumbnailPerformanceEvent(built,performance);
    check(event["cached"]==4 && event["source_bytes_read"]==0 && event["written_bytes"]==0
      && performance.work.seconds[ThumbnailMetrics::Decode]==0 && performance.work.seconds[ThumbnailMetrics::EncodeWrite]==0
      && performance.work.cpuSeconds[ThumbnailMetrics::Decode]==0 && performance.work.cpuSeconds[ThumbnailMetrics::EncodeWrite]==0,
      "Warm report counted source decodes or writes");
    logThumbnailPerformance(event);
    check(savedReport()==event,"Latest report did not replace previous run");
    check(thumbnailPerformanceEvent(built,performance,false,true)["status"]=="error","Error report status was lost");

    // A source that cannot be decoded fails once per version, and is retried after it changes.
    std::ofstream(root/"library/broken.png")<<"not an image";
    built=buildLayerThumbnails(1,ThumbnailPriority::Background,{},alive,0,{},&performance);
    check(built.total==5 && built.failed==1 && !built.created,"Broken source was not reported");
    check(performance.writeLimitBytes==thumbnailBudget,"Background warming lost its write allowance");
    check(thumbnailPerformanceEvent(built,performance)["failed"]==1,"Report omitted unreadable source");
    built=buildLayerThumbnails(1,ThumbnailPriority::Background,{},alive);
    check(built.failed==1 && !built.created,"Broken source was not remembered");
    png(root/"library/broken.png",24);
    built=buildLayerThumbnails(1,ThumbnailPriority::Background,{},alive);
    check(built.created==1 && !built.failed,"Changed source was not retried");

    // Cancelling before the workers start leaves the rest undone.
    fs::remove_all(root/"XDG_CACHE_HOME");
    std::atomic_bool cancel=true;
    built=buildLayerThumbnails(1,ThumbnailPriority::Foreground,[&](const ThumbnailProgress&){cancel=false;},cancel,0,{},&performance);
    check(built.total==5 && built.done<built.total && !built.created,"Cancelled build kept going");
    check(thumbnailPerformanceEvent(built,performance,true)["status"]=="cancelled" && performance.writtenBytes==0,"Cancellation report was wrong");
    check(performance.work.cpuTimeAvailable && performance.work.cpuSeconds[ThumbnailMetrics::Decode]==0,
      "Cancelled build invented decode CPU time");

    // Reserve exactly one real encoded thumbnail, independently of worker count.
    const auto first=warmThumbnail(root/"library/a.png",layerThumbnailSize);
    check(first.created && first.bytes>0,"Cannot measure thumbnail fixture");
    fs::remove_all(root/"XDG_CACHE_HOME");
    built=buildLayerThumbnails(2,ThumbnailPriority::Foreground,{},alive,first.bytes,{},&performance);
    check(built.full && built.created==1 && built.done<built.total,"Full cache did not stop the build");
    check(thumbnailCacheBytes(layerThumbnailSize)==first.bytes,"Workers exceeded the exact byte budget");
    check(performance.writtenBytes==first.bytes && thumbnailPerformanceEvent(built,performance)["status"]=="write_limit",
      "Explicit allowance report counted rejected writes");

    fs::remove_all(root/"XDG_CACHE_HOME");
    concurrentWarmers(root/"library/a.png",root/"library/b.png",first.bytes);
    // Existing files are still cache hits at the budget; no decoder needs to run.
    const auto cached=warmThumbnail(root/"library/a.png",layerThumbnailSize,first.bytes);
    const auto other=warmThumbnail(root/"library/b.png",layerThumbnailSize,first.bytes);
    check(!cached.created && !other.created && !cached.failed && !other.failed && !cached.full && !other.full,"A full cache lost its existing thumbnail");

    // Another app owns its thumbnails: they neither consume this run's write
    // allowance nor get evicted. A sparse file models a large existing cache.
    fs::remove_all(root/"XDG_CACHE_HOME");
    const auto external=root/"XDG_CACHE_HOME/thumbnails/large/external.png";
    bool inserted=false;
    built=buildLayerThumbnails(2,ThumbnailPriority::Foreground,[&](const ThumbnailProgress&) {
      if(inserted)return;
      inserted=true;fs::create_directories(external.parent_path());
      {std::ofstream file(external);file<<'x';}
      fs::resize_file(external,thumbnailBudget-1);
      fs::last_write_time(external,fs::file_time_type::clock::now()-std::chrono::hours(1));
    },alive);
    check(!built.full && built.created==5 && !built.failed,"Other desktop thumbnails consumed this build's allowance");
    check(fs::exists(external) && fs::file_size(external)==thumbnailBudget-1,"Warmer evicted another writer's thumbnail");

    // Foreground warming uses the app's temporary folder, including in the build itself.
    fs::remove_all(root/"XDG_CACHE_HOME");
    built=buildLayerThumbnails(2,ThumbnailPriority::Foreground,{},alive,0,root/"override");
    check(built.total==4 && built.created==4 && !built.full,"Build ignored the temporary library folder");

    // Measure real WebP bitstreams, including alpha and the unscaled small-image path.
    ThumbnailMetrics webpMetrics;ThumbnailWriteBudget webpBudget;
    const auto webpDirectory=root/"webp-library";fs::create_directory(webpDirectory);
    for(int fixture=0;fixture<3;++fixture) {
      const int width=fixture==2?48:384,height=fixture==2?24:192;
      std::vector<std::uint8_t> pixels(std::size_t(width)*height*4);
      for(std::size_t i=0;i<pixels.size();i+=4){pixels[i]=i%251;pixels[i+1]=80;pixels[i+2]=190;pixels[i+3]=128;}
      std::uint8_t* bytes=nullptr;
      const auto length=fixture==0?WebPEncodeRGBA(pixels.data(),width,height,width*4,80,&bytes)
        :WebPEncodeLosslessRGBA(pixels.data(),width,height,width*4,&bytes);
      check(length>0,"Cannot encode WebP profiling fixture");
      const auto path=webpDirectory/("profile-"+std::to_string(fixture)+".webp");
      {std::ofstream file(path,std::ios::binary);file.write(reinterpret_cast<char*>(bytes),length);}WebPFree(bytes);
      check(warmThumbnail(path,256,webpBudget,&webpMetrics).created,"WebP profiling fixture did not build");
      ThumbnailMetrics cachedMetrics;
      const auto hit=warmThumbnail(path,256,webpBudget,&cachedMetrics);
      check(!hit.created && !hit.failed && cachedMetrics.webpFormats==std::array<std::uint64_t,3>{}
        && cachedMetrics.webpDecodeSeconds==std::array<double,3>{},"WebP cache hit was reported as an original decode");
    }
    check(webpMetrics.webpFormats==std::array<std::uint64_t,3>{0,1,2} && webpMetrics.webpAlpha==3
      && webpMetrics.webpAnimated==0 && webpMetrics.scaledWebp==2,"Incorrect WebP subtype or scaling counts");
    check(webpMetrics.webpDecodeSeconds[1]>0 && webpMetrics.webpDecodeSeconds[2]>0,"WebP subtype timings missing");
    check(webpMetrics.webpDecodeCpuSeconds[1]>0 && webpMetrics.webpDecodeCpuSeconds[2]>0,"WebP subtype CPU timings missing");
    performance.work=webpMetrics;event=thumbnailPerformanceEvent({},performance);
    check(event["webp"]["lossy"]==1 && event["webp"]["lossless"]==2 && !event["webp"]["decoder_version"].get<std::string>().empty(),
      "Report omitted WebP decoder diagnostics");
    fs::remove_all(root/"XDG_CACHE_HOME");
    built=buildLayerThumbnails(2,ThumbnailPriority::Foreground,{},alive,0,webpDirectory,&performance);
    check(!built.failed && performance.work.webpFormats==std::array<std::uint64_t,3>{0,1,2}
      && performance.work.webpAlpha==3 && performance.work.webpDecodeSeconds[1]>0 && performance.work.webpDecodeSeconds[2]>0
      && performance.work.webpDecodeCpuSeconds[1]>0 && performance.work.webpDecodeCpuSeconds[2]>0,
      "Worker aggregation lost WebP profiling data");

    fs::remove_all(root);
    std::cout<<"thumbnail warmer checks passed\n";return 0;
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';fs::remove_all(root);return 1;}
}
