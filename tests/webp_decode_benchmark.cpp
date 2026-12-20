// Isolate WebP decoding from filesystem reads and PNG cache encoding.
// DIRECTORY [RUNS [WORKERS [SIZE [default|threaded|fast [REPEATS]]]]]
#include <webp/decode.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <thread>
#include <vector>
#include <time.h>

namespace fs=std::filesystem;
using Json=nlohmann::json;
using Clock=std::chrono::steady_clock;
struct Source {std::vector<std::uint8_t> bytes;WebPBitstreamFeatures features{};};
double cpuSeconds(){timespec time{};clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&time);return time.tv_sec+time.tv_nsec/1e9;}
std::vector<std::uint8_t> decode(const Source& source,int target,const std::string& mode) {
  WebPDecoderConfig config;
  if(!WebPInitDecoderConfig(&config))throw std::runtime_error("WebP ABI mismatch");
  const float scale=std::min(1.0F,float(target)/std::max(source.features.width,source.features.height));
  const int width=std::max(1,int(std::lround(source.features.width*scale)));
  const int height=std::max(1,int(std::lround(source.features.height*scale)));
  std::vector<std::uint8_t> pixels(std::size_t(width)*height*4);
  config.options.use_scaling=scale<1.0F;config.options.scaled_width=width;config.options.scaled_height=height;
  config.options.use_threads=mode=="threaded";
  config.options.bypass_filtering=mode=="fast";config.options.no_fancy_upsampling=mode=="fast";
  config.output.colorspace=MODE_RGBA;config.output.is_external_memory=1;
  config.output.u.RGBA.rgba=pixels.data();config.output.u.RGBA.stride=width*4;config.output.u.RGBA.size=pixels.size();
  const auto status=WebPDecode(source.bytes.data(),source.bytes.size(),&config);
  WebPFreeDecBuffer(&config.output);
  if(status!=VP8_STATUS_OK)throw std::runtime_error("WebP decode failed: "+std::to_string(status));
  return pixels;
}
int main(int argc,char** argv) {
  try {
    if(argc<2 || argc>7)throw std::runtime_error("Usage: webp-decode-benchmark DIRECTORY [RUNS [WORKERS [SIZE [default|threaded|fast [REPEATS]]]]]");
    const int runs=argc>2?std::stoi(argv[2]):3,workers=argc>3?std::stoi(argv[3]):1,target=argc>4?std::stoi(argv[4]):256;
    const std::string mode=argc>5?argv[5]:"default";
    const int repeats=argc>6?std::stoi(argv[6]):1;
    if(runs<1 || runs>100 || workers<1 || workers>256 || target<1 || target>1024
        || repeats<1 || repeats>100 || (mode!="default" && mode!="threaded" && mode!="fast"))throw std::runtime_error("Invalid benchmark options");
    std::vector<fs::path> paths;
    for(const auto& item:fs::recursive_directory_iterator(argv[1]))if(item.is_regular_file() && item.path().extension()==".webp")paths.push_back(item.path());
    std::sort(paths.begin(),paths.end());
    std::vector<Source> sources;std::uint64_t totalBytes=0,pixels=0,alpha=0;std::array<unsigned,3> counts{};
    for(const auto& path:paths) {
      const auto bytes=fs::file_size(path);
      if(bytes>128*1024*1024 || totalBytes+bytes>2ULL*1024*1024*1024)throw std::runtime_error("Corpus exceeds benchmark memory limit");
      Source source;source.bytes.resize(bytes);std::ifstream input(path,std::ios::binary);
      if(!input.read(reinterpret_cast<char*>(source.bytes.data()),bytes)
          || WebPGetFeatures(source.bytes.data(),bytes,&source.features)!=VP8_STATUS_OK
          || source.features.has_animation || source.features.width<=0 || source.features.height<=0
          || std::uint64_t(source.features.width)*source.features.height>64*1024*1024)
        throw std::runtime_error("Invalid, animated or oversized corpus entry: "+path.string());
      totalBytes+=bytes;pixels+=std::uint64_t(source.features.width)*source.features.height;
      ++counts[std::clamp(source.features.format,0,2)];alpha+=source.features.has_alpha;
      sources.push_back(std::move(source));
    }
    if(sources.empty())throw std::runtime_error("No WebP sources");
    // Validate options against the existing decoder before any timed run.
    std::size_t changed=0;
    for(const auto& source:sources)if(mode!="default") {
      const auto reference=decode(source,target,"default"),candidate=decode(source,target,mode);
      if(reference!=candidate)++changed;
    }
    const int version=WebPGetDecoderVersion();
    const auto jobs=sources.size()*repeats;
    for(int run=1;run<=runs;++run) {
      std::atomic_size_t next=0,failures=0;std::mutex merge;
      std::array<double,3> decodeSeconds{};const double cpuStart=cpuSeconds();const auto start=Clock::now();
      {
        std::vector<std::jthread> pool;
        for(int i=0;i<workers;++i)pool.emplace_back([&] {
          std::array<double,3> local{};
          for(auto at=next++;at<jobs;at=next++) {
            const auto& source=sources[at%sources.size()];
            const auto before=Clock::now();
            try {decode(source,target,mode);}catch(const std::exception&){++failures;}
            local[std::clamp(source.features.format,0,2)]+=std::chrono::duration<double>(Clock::now()-before).count();
          }
          std::lock_guard lock(merge);for(int j=0;j<3;++j)decodeSeconds[j]+=local[j];
        });
      }
      const double elapsed=std::chrono::duration<double>(Clock::now()-start).count(),cpu=cpuSeconds()-cpuStart;
      std::cout<<Json{{"event","webp_decode_benchmark"},{"run",run},{"mode",mode},{"workers",workers},{"size",target},
        {"hardware_threads",std::thread::hardware_concurrency()},
        {"webp_version",std::to_string(version>>16)+"."+std::to_string((version>>8)&255)+"."+std::to_string(version&255)},
        {"images",jobs},{"unique_sources",sources.size()},{"repeats",repeats},{"preloaded_bytes",totalBytes},{"source_pixels",pixels*repeats},{"alpha",alpha*repeats},
        {"lossy",counts[1]*repeats},{"lossless",counts[2]*repeats},{"unknown",counts[0]*repeats},{"sources_with_changed_pixels",changed},
        {"wall_seconds",elapsed},{"process_cpu_seconds",cpu},{"images_per_second",jobs/elapsed},
        {"worker_seconds",{{"lossy",decodeSeconds[1]},{"lossless",decodeSeconds[2]},{"unknown",decodeSeconds[0]}}},
        {"failed",failures.load()}}.dump()<<std::endl;
      if(failures)return 1;
    }
    return 0;
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
