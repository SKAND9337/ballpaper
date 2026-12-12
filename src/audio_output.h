#pragma once
#include <memory>
#include <span>
#include <string>
namespace ballpaper {
// Bounded, nonblocking stereo float audio. PulseAudio also covers PipeWire's Pulse server.
class AudioOutput {
public:
  AudioOutput();
  ~AudioOutput();
  void push(std::span<const float> samples);
  void gain(float value);
  std::string error() const;

private:
  struct State;
  std::unique_ptr<State> state;
};
} // namespace ballpaper
