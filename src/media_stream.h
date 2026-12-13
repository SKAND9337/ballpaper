#pragma once
#include "model.h"
#include <array>
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
namespace ballpaper {
class AudioOutput;
struct VideoFrame {
  int width = 0, height = 0, sourceHeight = 0;
  double aspect = 1;
  bool fullRange = false;
  float kr = .299F, kb = .114F;
  std::uint64_t serial = 0;
  std::array<std::vector<std::uint8_t>, 3> planes;
};
// One demux/decode worker per source. No Wayland or GL calls on this worker.
class MediaStream {
public:
  explicit MediaStream(fs::path path, int maxDimension);
  ~MediaStream();
  MediaStream(const MediaStream &) = delete;
  std::uint64_t attach(bool paused);
  void detach(std::uint64_t id);
  void playback(std::uint64_t id, bool paused, bool muted, int volume);
  std::shared_ptr<const VideoFrame> frame() const;
  Json status() const;
  int descriptor() const { return wakeFd; }
  void drain();

private:
  void decode(bool allowHardware = true);
  void notify();
  struct Consumer {
    bool paused = false, muted = true;
    int volume = 50;
  };
  fs::path path;
  int maxDimension, wakeFd = -1;
  mutable std::mutex mutex;
  std::condition_variable changed;
  std::map<std::uint64_t, Consumer> consumers;
  std::shared_ptr<const VideoFrame> latest;
  std::string failure, audioFailure, decoder = "opening";
  std::atomic_bool stopped = false;
  std::uint64_t nextConsumer = 0, decoded = 0, instance = 0;
  std::uint64_t completedLoops = 0;
  bool hasAudio = false;
  std::shared_ptr<AudioOutput> audioOutput;
  std::thread worker;
};
} // namespace ballpaper
