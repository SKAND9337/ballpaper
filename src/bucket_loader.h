#pragma once
#include "buckets.h"
#include <future>
#include <memory>
#include <optional>
namespace ballpaper {
// Slow probes and filesystem scans never run on the compositor/IPC thread.
class BucketLoader {
public:
  ~BucketLoader();
  std::optional<std::vector<Item>> get(const Json& config,const std::string& bucket,const fs::path& directory);
private:
  struct Job {
    std::shared_ptr<std::atomic_bool> alive;
    std::future<std::vector<Item>> future;
    std::optional<std::vector<Item>> items;
    std::string error;
    std::chrono::steady_clock::time_point expires;
  };
  std::map<std::string,Job> jobs;
};
}
