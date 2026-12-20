// Run explicitly: thumbnail-cache-benchmark DIRECTORY [RUNS [THREADS]].
// Every run owns a temporary cache/config; the real desktop cache is never touched.
#include "thumbnail_warmer.h"
#include "decoder.h"
#include <chrono>
#include <iostream>
#include <unistd.h>
using namespace ballpaper;
int main(int argc,char** argv) {
  if(argc<2 || argc>4){std::cerr<<"Usage: thumbnail-cache-benchmark DIRECTORY [RUNS [THREADS]]\n";return 2;}
  try {
    const auto directory=fs::absolute(argv[1]);
    const int runs=argc>2?std::stoi(argv[2]):3;
    const int threads=argc>3?std::stoi(argv[3]):0;
    if(runs<1 || runs>100 || threads<0 || threads>256 || !fs::is_directory(directory))return 2;
    std::atomic_bool alive=true;
    for(int run=0;run<runs;++run) {
      char pattern[]="/tmp/ballpaper-thumbnail-benchmark-XXXXXX";
      if(!mkdtemp(pattern))throw std::runtime_error("Cannot create benchmark cache");
      struct Temporary {fs::path path;~Temporary(){std::error_code error;fs::remove_all(path,error);}} temporary{pattern};
      for(const char* key:{"XDG_CACHE_HOME","XDG_CONFIG_HOME","XDG_STATE_HOME"})setenv(key,pattern,1);
      for(const char* phase:{"cold","cached"}) {
        const auto start=std::chrono::steady_clock::now();
        ThumbnailPerformance performance;
        const auto result=buildLayerThumbnails(threads,ThumbnailPriority::Foreground,{},alive,0,directory,&performance);
        const double seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
        auto report=thumbnailPerformanceEvent(result,performance);report["trigger"]="benchmark";
        std::cout<<Json{{"run",run+1},{"phase",phase},{"tier",layerThumbnailSize},{"seconds",seconds},
          {"total",result.total},{"created",result.created},{"failed",result.failed},{"full",result.full},
          {"cache_bytes",thumbnailCacheBytes(layerThumbnailSize)},{"performance",report}}.dump()<<std::endl;
        if(result.failed || result.full)return 1;
      }
    }
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
