#include "bucket_loader.h"
namespace ballpaper {
BucketLoader::~BucketLoader(){for(auto& [key,job]:jobs)*job.alive=false;}
std::optional<std::vector<Item>> BucketLoader::get(const Json& config,const std::string& bucket,const fs::path& directory) {
  const auto key=Json::array({directory.string(),bucket,config.at("buckets").at(bucket)}).dump();
  const auto now=std::chrono::steady_clock::now();
  if(auto found=jobs.find(key);found!=jobs.end()) {
    auto& job=found->second;
    if(job.future.valid()) {
      if(job.future.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return {};
      try{job.items=job.future.get();job.expires=now+std::chrono::seconds(1);}catch(const std::exception& e){job.error=e.what();job.expires=now+std::chrono::seconds(10);}
    }
    if(now<job.expires){if(!job.error.empty())throw std::runtime_error(job.error);return job.items;}
    jobs.erase(found);
  }
  // Retire completed scans and cap concurrent helper processes.
  for(auto it=jobs.begin();it!=jobs.end();) {
    if(now>=it->second.expires && (!it->second.future.valid() || it->second.future.wait_for(std::chrono::seconds(0))==std::future_status::ready))it=jobs.erase(it);else ++it;
  }
  if(jobs.size()>=8)return {};
  auto alive=std::make_shared<std::atomic_bool>(true);
  auto future=std::async(std::launch::async,[config,bucket,directory,alive]{return bucketItems(config,bucket,directory,alive.get());});
  jobs.emplace(key,Job{alive,std::move(future),{}, {},now});return {};
}
}
