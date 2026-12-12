#include "audio_output.h"
#include <cstdint>
#include <pulse/pulseaudio.h>
#include <algorithm>
#include <array>
#include <vector>
namespace ballpaper {
struct AudioOutput::State {
  pa_threaded_mainloop *loop = nullptr;
  pa_context *context = nullptr;
  pa_stream *stream = nullptr;
  std::vector<float> queue;
  std::size_t offset = 0;
  float volume = 0;
  std::string failure;
  bool started = false;
  static void done(pa_operation *op) {
    if (op)
      pa_operation_unref(op);
  }
  void cork() {
    if (!stream || pa_stream_get_state(stream) != PA_STREAM_READY)
      return;
    done(pa_stream_cork(stream, volume <= 0, nullptr, nullptr));
    if (volume <= 0) {
      queue.clear();
      offset = 0;
      done(pa_stream_flush(stream, nullptr, nullptr));
    }
  }
  void write(std::size_t bytes) {
    if (volume <= 0)
      return;
    // Never manufacture a large silent backlog: underflow is preferable to stale sound.
    const auto count = std::min(bytes / sizeof(float), queue.size() - offset) & ~std::size_t(1);
    if (!count)
      return;
    std::vector<float> scaled(count);
    for (std::size_t i = 0; i < count; ++i)
      scaled[i] = std::clamp(queue[offset + i] * volume, -1.F, 1.F);
    if (pa_stream_write(stream, scaled.data(), count * sizeof(float), nullptr, 0, PA_SEEK_RELATIVE) < 0)
      failure = pa_strerror(pa_context_errno(context));
    offset += count;
    if (offset == queue.size()) {
      queue.clear();
      offset = 0;
    }
  }
  State() {
    loop = pa_threaded_mainloop_new();
    if (!loop) {
      failure = "Cannot create audio main loop";
      return;
    }
    context = pa_context_new(pa_threaded_mainloop_get_api(loop), "Ballpaper wallpapers");
    if (!context) {
      failure = "Cannot create audio context";
      return;
    }
    pa_context_set_state_callback(
        context,
        [](pa_context *ctx, void *data) {
          auto &s = *static_cast<State *>(data);
          if (pa_context_get_state(ctx) == PA_CONTEXT_READY) {
            const pa_sample_spec spec{PA_SAMPLE_FLOAT32NE, 48000, 2};
            s.stream = pa_stream_new(ctx, "Wallpaper audio", &spec, nullptr);
            if (!s.stream) {
              s.failure = "Cannot create wallpaper audio stream";
              return;
            }
            pa_stream_set_state_callback(
                s.stream,
                [](pa_stream *stream, void *data) {
                  auto &s = *static_cast<State *>(data);
                  if (pa_stream_get_state(stream) == PA_STREAM_READY)
                    s.cork();
                  else if (pa_stream_get_state(stream) == PA_STREAM_FAILED)
                    s.failure = pa_strerror(pa_context_errno(s.context));
                },
                &s);
            pa_stream_set_write_callback(
                s.stream,
                [](pa_stream *, std::size_t bytes, void *data) { static_cast<State *>(data)->write(bytes); },
                &s);
            pa_buffer_attr buffer{48000 * 2 * 4 / 4, 48000 * 2 * 4 / 20, static_cast<std::uint32_t>(-1),
                                  48000 * 2 * 4 / 100, static_cast<std::uint32_t>(-1)};
            if (pa_stream_connect_playback(
                    s.stream, nullptr, &buffer,
                    static_cast<pa_stream_flags_t>(PA_STREAM_START_CORKED | PA_STREAM_ADJUST_LATENCY),
                    nullptr, nullptr) < 0)
              s.failure = pa_strerror(pa_context_errno(ctx));
          } else if (pa_context_get_state(ctx) == PA_CONTEXT_FAILED)
            s.failure = pa_strerror(pa_context_errno(ctx));
        },
        this);
    if (pa_context_connect(context, nullptr, PA_CONTEXT_NOAUTOSPAWN, nullptr) < 0) {
      failure = pa_strerror(pa_context_errno(context));
      return;
    }
    if (pa_threaded_mainloop_start(loop) < 0) {
      failure = "Cannot start audio main loop";
      return;
    }
    started = true;
  }
  ~State() {
    if (started)
      pa_threaded_mainloop_stop(loop);
    if (stream) {
      pa_stream_set_state_callback(stream, nullptr, nullptr);
      pa_stream_set_write_callback(stream, nullptr, nullptr);
      pa_stream_disconnect(stream);
      pa_stream_unref(stream);
    }
    if (context) {
      pa_context_set_state_callback(context, nullptr, nullptr);
      pa_context_disconnect(context);
      pa_context_unref(context);
    }
    if (loop)
      pa_threaded_mainloop_free(loop);
  }
};
AudioOutput::AudioOutput() : state(std::make_unique<State>()) {}
AudioOutput::~AudioOutput() = default;
void AudioOutput::gain(float value) {
  if (!state->loop)
    return;
  pa_threaded_mainloop_lock(state->loop);
  const bool toggle = (state->volume <= 0) != (value <= 0);
  state->volume = value;
  if (toggle)
    state->cork();
  pa_threaded_mainloop_unlock(state->loop);
}
void AudioOutput::push(std::span<const float> samples) {
  if (!state->loop)
    return;
  pa_threaded_mainloop_lock(state->loop);
  if (state->volume > 0 && state->failure.empty()) {
    if (state->offset) {
      state->queue.erase(state->queue.begin(), state->queue.begin() + state->offset);
      state->offset = 0;
    }
    constexpr std::size_t maximum = 48000 * 2 / 4;
    if (samples.size() <= maximum) {
      if (state->queue.size() + samples.size() > maximum)
        state->queue.clear();
      state->queue.insert(state->queue.end(), samples.begin(), samples.end());
    }
    if (state->stream && pa_stream_get_state(state->stream) == PA_STREAM_READY) {
      const auto bytes = pa_stream_writable_size(state->stream);
      if (bytes != static_cast<std::size_t>(-1))
        state->write(bytes);
    }
  }
  pa_threaded_mainloop_unlock(state->loop);
}
std::string AudioOutput::error() const {
  if (!state->loop)
    return state->failure;
  pa_threaded_mainloop_lock(state->loop);
  const auto message = state->failure;
  pa_threaded_mainloop_unlock(state->loop);
  return message;
}
} // namespace ballpaper
