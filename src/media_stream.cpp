#include "media_stream.h"
#include "audio_output.h"
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
#include <libavutil/pixdesc.h>
#include <libavutil/channel_layout.h>
#include <libswscale/swscale.h>
#include <libswresample/swresample.h>
}
#include <algorithm>
#include <cmath>
#include <cstring>
#include <sys/eventfd.h>
#include <unistd.h>
namespace ballpaper {
namespace {
using Clock = std::chrono::steady_clock;
std::string avError(int result) {
  char text[AV_ERROR_MAX_STRING_SIZE]{};
  av_strerror(result, text, sizeof(text));
  return text;
}
void requireAv(int result, const char *action) {
  if (result < 0)
    throw std::runtime_error(std::string(action) + ": " + avError(result));
}
using HardwareDevice = std::shared_ptr<AVBufferRef>;
HardwareDevice sharedDevice(AVHWDeviceType type) {
  static std::mutex mutex;
  static std::map<AVHWDeviceType, std::weak_ptr<AVBufferRef>> devices;
  std::lock_guard lock(mutex);
  if (auto device = devices[type].lock())
    return device;
  AVBufferRef *buffer = nullptr;
  if (av_hwdevice_ctx_create(&buffer, type, nullptr, nullptr, 0) < 0)
    return {};
  HardwareDevice device(buffer, [](AVBufferRef *ref) { av_buffer_unref(&ref); });
  devices[type] = device;
  return device;
}
struct DecodeContext {
  AVFormatContext *input = avformat_alloc_context();
  AVCodecContext *video = nullptr, *audio = nullptr;
  AVPacket *packet = av_packet_alloc();
  AVFrame *frame = av_frame_alloc(), *transferred = av_frame_alloc(), *audioFrame = av_frame_alloc();
  SwsContext *scaler = nullptr;
  SwrContext *resampler = nullptr;
  ~DecodeContext() {
    swr_free(&resampler);
    sws_freeContext(scaler);
    av_frame_free(&audioFrame);
    av_frame_free(&transferred);
    av_frame_free(&frame);
    av_packet_free(&packet);
    avcodec_free_context(&audio);
    avcodec_free_context(&video);
    avformat_close_input(&input);
  }
};
} // namespace
MediaStream::MediaStream(fs::path path, int maxDimension)
    : path(std::move(path)), maxDimension(std::clamp(maxDimension, 128, 7680)) {
  static std::atomic_uint64_t counter = 0;
  instance = ++counter;
  wakeFd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
  if (wakeFd < 0)
    throw std::runtime_error("Cannot create video frame notification");
  worker = std::thread([this] { decode(); });
}
MediaStream::~MediaStream() {
  stopped = true;
  changed.notify_all();
  if (worker.joinable())
    worker.join();
  audioOutput.reset();
  if (wakeFd >= 0)
    close(wakeFd);
}
void MediaStream::notify() {
  const std::uint64_t one = 1;
  const auto result = write(wakeFd, &one, sizeof(one));
  (void)result;
}
void MediaStream::drain() {
  std::uint64_t count;
  while (read(wakeFd, &count, sizeof(count)) == sizeof(count)) {
  };
}
std::uint64_t MediaStream::attach(bool paused) {
  std::lock_guard lock(mutex);
  const auto id = ++nextConsumer;
  consumers.emplace(id, Consumer{paused});
  changed.notify_all();
  return id;
}
void MediaStream::detach(std::uint64_t id) {
  playback(id, true, true, 0);
  std::lock_guard lock(mutex);
  consumers.erase(id);
  changed.notify_all();
}
void MediaStream::playback(std::uint64_t id, bool paused, bool muted, int volume) {
  float gain = 0;
  {
    std::lock_guard lock(mutex);
    if (auto at = consumers.find(id); at != consumers.end())
      at->second = {paused, muted, volume};
    for (const auto &[key, c] : consumers)
      if (!c.paused && !c.muted)
        gain += c.volume / 100.F;
    if (audioOutput)
      audioOutput->gain(gain);
    changed.notify_all();
  }
}
std::shared_ptr<const VideoFrame> MediaStream::frame() const {
  std::lock_guard lock(mutex);
  return latest;
}
Json MediaStream::status() const {
  std::lock_guard lock(mutex);
  std::size_t bytes = 0;
  if (latest)
    for (const auto &plane : latest->planes)
      bytes += plane.size();
  return {{"backend", "ffmpeg"},
          {"decoder", decoder},
          {"stream_id", instance},
          {"consumers", consumers.size()},
          {"decoded_frames", decoded},
          {"completed_loops", completedLoops},
          {"frame_bytes", bytes},
          {"width", latest ? latest->width : 0},
          {"height", latest ? latest->height : 0},
          {"audio", hasAudio},
          {"audio_error", audioFailure},
          {"error", failure}};
}
void MediaStream::decode(bool allowHardware) {
  bool usedHardware = false;
  try {
    DecodeContext c;
    if (!c.input || !c.packet || !c.frame || !c.transferred || !c.audioFrame)
      throw std::runtime_error("Cannot allocate video decoder");
    c.input->interrupt_callback = {
        [](void *data) { return static_cast<MediaStream *>(data)->stopped.load() ? 1 : 0; }, this};
    c.input->probesize = 4 * 1024 * 1024;
    c.input->max_analyze_duration = 3 * AV_TIME_BASE;
    requireAv(avformat_open_input(&c.input, path.c_str(), nullptr, nullptr), "Cannot open video");
    requireAv(avformat_find_stream_info(c.input, nullptr), "Cannot read video streams");
    const AVCodec *codec = nullptr;
    const int videoIndex = av_find_best_stream(c.input, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
    requireAv(videoIndex, "No video stream");
    const auto *videoStream = c.input->streams[videoIndex];
    c.video = avcodec_alloc_context3(codec);
    if (!c.video)
      throw std::runtime_error("Cannot allocate video codec");
    requireAv(avcodec_parameters_to_context(c.video, videoStream->codecpar), "Cannot configure video codec");
    c.video->thread_count = 2;
    c.video->max_pixels = 64 * 1024 * 1024;
    AVPixelFormat hardwareFormat = AV_PIX_FMT_NONE;
    HardwareDevice device;
    std::string hardware = "software";
    // Prefer VAAPI before CUDA: hybrid laptops can decode on the integrated
    // device without waking a discrete NVIDIA GPU just to display a wallpaper.
    for (const auto preferred : {AV_HWDEVICE_TYPE_VAAPI, AV_HWDEVICE_TYPE_CUDA}) {
      if (!allowHardware || usedHardware)
        break;
      for (int index = 0; const auto *config = avcodec_get_hw_config(codec, index); ++index) {
        if (!allowHardware)
          break;
        if (!(config->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX))
          continue;
        if (config->device_type != preferred)
          continue;
        if (config->device_type == AV_HWDEVICE_TYPE_VAAPI && !fs::exists("/dev/dri"))
          continue;
        if (config->device_type == AV_HWDEVICE_TYPE_CUDA && !fs::exists("/dev/nvidiactl"))
          continue;
        device = sharedDevice(config->device_type);
        if (!device)
          continue;
        c.video->hw_device_ctx = av_buffer_ref(device.get());
        if (!c.video->hw_device_ctx)
          throw std::runtime_error("Cannot reference video hardware device");
        hardwareFormat = config->pix_fmt;
        hardware = av_hwdevice_get_type_name(config->device_type);
        usedHardware = true;
        c.video->opaque = &hardwareFormat;
        c.video->get_format = [](AVCodecContext *ctx, const AVPixelFormat *candidates) {
          const auto desired = *static_cast<AVPixelFormat *>(ctx->opaque);
          for (auto at = candidates; *at != AV_PIX_FMT_NONE; ++at)
            if (*at == desired)
              return *at;
          for (auto at = candidates; *at != AV_PIX_FMT_NONE; ++at) {
            const auto *desc = av_pix_fmt_desc_get(*at);
            if (desc && !(desc->flags & AV_PIX_FMT_FLAG_HWACCEL))
              return *at;
          }
          return AV_PIX_FMT_NONE;
        };
        break;
      }
    }
    requireAv(avcodec_open2(c.video, codec, nullptr), "Cannot start video decoder");
    {
      std::lock_guard lock(mutex);
      decoder = hardware + " / " + codec->name;
    }
    const AVCodec *audioCodec = nullptr;
    const int audioIndex = av_find_best_stream(c.input, AVMEDIA_TYPE_AUDIO, -1, -1, &audioCodec, 0);
    if (audioIndex >= 0) {
      c.audio = avcodec_alloc_context3(audioCodec);
      if (c.audio && avcodec_parameters_to_context(c.audio, c.input->streams[audioIndex]->codecpar) >= 0 &&
          avcodec_open2(c.audio, audioCodec, nullptr) >= 0) {
        std::lock_guard lock(mutex);
        hasAudio = true;
      } else {
        avcodec_free_context(&c.audio);
        std::lock_guard lock(mutex);
        audioFailure = "Cannot decode this video's audio";
      }
    }
    const auto rate = av_guess_frame_rate(c.input, const_cast<AVStream *>(videoStream), nullptr);
    const double frameDuration =
        rate.num > 0 && rate.den > 0 ? std::clamp(av_q2d(av_inv_q(rate)), .001, 1.) : 1. / 30.;
    auto wall = Clock::now();
    double firstTimestamp = 0, lastTimestamp = -1, loopPosition = 0;
    bool firstFrame = true;
    std::uint64_t framesThisLoop = 0;
    std::array<std::shared_ptr<VideoFrame>, 3> buffers;
    auto anyPlaying = [&] {
      return std::ranges::any_of(consumers, [](const auto &pair) { return !pair.second.paused; });
    };
    auto waitUntil = [&](double seconds) {
      std::unique_lock lock(mutex);
      for (;;) {
        if (stopped)
          return false;
        if (latest && !anyPlaying()) {
          const auto start = Clock::now();
          changed.wait(lock, [&] { return stopped || anyPlaying(); });
          wall += Clock::now() - start;
          continue;
        }
        const auto target =
            wall + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(seconds));
        if (Clock::now() >= target)
          return true;
        changed.wait_until(lock, target);
      }
    };
    auto videoFrame = [&] {
      AVFrame *frame = c.frame;
      if (frame->hw_frames_ctx) {
        av_frame_unref(c.transferred);
        requireAv(av_hwframe_transfer_data(c.transferred, frame, 0), "Cannot transfer decoded video");
        av_frame_copy_props(c.transferred, frame);
        frame = c.transferred;
      }
      double timestamp = frame->best_effort_timestamp == AV_NOPTS_VALUE
                             ? (lastTimestamp < 0 ? 0 : lastTimestamp + frameDuration)
                             : frame->best_effort_timestamp * av_q2d(videoStream->time_base);
      if (firstFrame) {
        firstTimestamp = timestamp;
        wall = Clock::now();
        firstFrame = false;
      }
      loopPosition = std::max(0., timestamp - firstTimestamp);
      // Broken or discontinuous timestamps should never hold a wallpaper for minutes.
      if (lastTimestamp >= 0 && (timestamp < lastTimestamp || timestamp - lastTimestamp > 10)) {
        wall = Clock::now();
        firstTimestamp = timestamp;
        loopPosition = 0;
      }
      lastTimestamp = timestamp;
      if (!waitUntil(loopPosition))
        return;
      ++framesThisLoop;
      if (frame->width <= 0 || frame->height <= 0 ||
          static_cast<std::int64_t>(frame->width) * frame->height > 64 * 1024 * 1024)
        throw std::runtime_error("Video frame dimensions exceed the decoder limit");
      const double ratio =
          std::min(1., static_cast<double>(maxDimension) / std::max(frame->width, frame->height));
      const int width = std::max(2, static_cast<int>(frame->width * ratio) & ~1),
                height = std::max(2, static_cast<int>(frame->height * ratio) & ~1);
      std::shared_ptr<VideoFrame> next;
      for (auto &buffer : buffers)
        if (!buffer || buffer.use_count() == 1) {
          if (!buffer)
            buffer = std::make_shared<VideoFrame>();
          next = buffer;
          break;
        }
      if (!next)
        next = std::make_shared<VideoFrame>();
      next->width = width;
      next->height = height;
      next->sourceHeight = frame->height;
      auto sar = frame->sample_aspect_ratio;
      if (sar.num <= 0 || sar.den <= 0)
        sar = videoStream->sample_aspect_ratio;
      next->aspect =
          static_cast<double>(frame->width) / frame->height * (sar.num > 0 && sar.den > 0 ? av_q2d(sar) : 1.);
      next->fullRange = frame->color_range == AVCOL_RANGE_JPEG;
      next->kr = frame->colorspace == AVCOL_SPC_BT709        ? .2126F
                 : frame->colorspace == AVCOL_SPC_BT2020_NCL ? .2627F
                                                             : .299F;
      next->kb = frame->colorspace == AVCOL_SPC_BT709        ? .0722F
                 : frame->colorspace == AVCOL_SPC_BT2020_NCL ? .0593F
                                                             : .114F;
      next->planes[0].resize(static_cast<std::size_t>(width) * height);
      next->planes[1].resize(static_cast<std::size_t>(width / 2) * (height / 2));
      next->planes[2].resize(static_cast<std::size_t>(width / 2) * (height / 2));
      const auto format = static_cast<AVPixelFormat>(frame->format);
      if ((format == AV_PIX_FMT_YUV420P || format == AV_PIX_FMT_YUVJ420P) && width == frame->width &&
          height == frame->height) {
        for (int plane = 0; plane < 3; ++plane) {
          const int w = plane ? width / 2 : width, h = plane ? height / 2 : height;
          for (int y = 0; y < h; ++y)
            std::memcpy(next->planes[plane].data() + y * w,
                        frame->data[plane] + static_cast<ptrdiff_t>(y) * frame->linesize[plane], w);
        }
        if (format == AV_PIX_FMT_YUVJ420P)
          next->fullRange = true;
      } else {
        c.scaler = sws_getCachedContext(c.scaler, frame->width, frame->height, format, width, height,
                                        AV_PIX_FMT_YUV420P, SWS_BILINEAR, nullptr, nullptr, nullptr);
        if (!c.scaler)
          throw std::runtime_error("Cannot convert video pixel format");
        const int *coefficients =
            sws_getCoefficients(frame->colorspace == AVCOL_SPC_BT709        ? SWS_CS_ITU709
                                : frame->colorspace == AVCOL_SPC_BT2020_NCL ? SWS_CS_BT2020
                                                                            : SWS_CS_ITU601);
        sws_setColorspaceDetails(c.scaler, coefficients, next->fullRange, coefficients, next->fullRange, 0,
                                 1 << 16, 1 << 16);
        std::uint8_t *data[]{next->planes[0].data(), next->planes[1].data(), next->planes[2].data(), nullptr};
        int strides[]{width, width / 2, width / 2, 0};
        requireAv(sws_scale(c.scaler, frame->data, frame->linesize, 0, frame->height, data, strides),
                  "Cannot scale video frame");
      }
      {
        std::lock_guard lock(mutex);
        decoder = (c.frame->hw_frames_ctx ? hardware : "software") + " / " + codec->name;
        next->serial = ++decoded;
        latest = std::move(next);
      }
      notify();
    };
    auto audioFrame = [&] {
      float gain = 0;
      std::shared_ptr<AudioOutput> sink;
      {
        std::lock_guard lock(mutex);
        for (const auto &[id, c] : consumers)
          if (!c.paused && !c.muted)
            gain += c.volume / 100.F;
        sink = audioOutput;
      }
      if (gain <= 0)
        return;
      if (!sink) {
        sink = std::make_shared<AudioOutput>();
        std::lock_guard lock(mutex);
        audioOutput = sink;
      }
      if (!c.resampler) {
        AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
        requireAv(swr_alloc_set_opts2(&c.resampler, &stereo, AV_SAMPLE_FMT_FLT, 48000,
                                      &c.audioFrame->ch_layout,
                                      static_cast<AVSampleFormat>(c.audioFrame->format),
                                      c.audioFrame->sample_rate, 0, nullptr),
                  "Cannot configure audio conversion");
        requireAv(swr_init(c.resampler), "Cannot initialise audio conversion");
      }
      const int capacity = swr_get_out_samples(c.resampler, c.audioFrame->nb_samples);
      if (capacity <= 0 || capacity > 48000 * 2)
        return;
      std::vector<float> samples(static_cast<std::size_t>(capacity) * 2);
      std::uint8_t *output[]{reinterpret_cast<std::uint8_t *>(samples.data())};
      const int count = swr_convert(c.resampler, output, capacity,
                                    const_cast<const std::uint8_t **>(c.audioFrame->extended_data),
                                    c.audioFrame->nb_samples);
      requireAv(count, "Cannot convert audio samples");
      // Serialize gain and submission with controls so an in-flight frame cannot
      // undo a mute/pause after it has been acknowledged on the main thread.
      std::lock_guard lock(mutex);
      gain = 0;
      for (const auto &[id, c] : consumers)
        if (!c.paused && !c.muted)
          gain += c.volume / 100.F;
      sink->gain(gain);
      sink->push(std::span(samples.data(), static_cast<std::size_t>(count) * 2));
      const auto error = sink->error();
      if (!error.empty())
        audioFailure = error;
    };
    bool audioEnabled = c.audio != nullptr;
    auto audioError = [&](const std::exception &e) {
      audioEnabled = false;
      std::lock_guard lock(mutex);
      audioFailure = e.what();
      if (audioOutput)
        audioOutput->gain(0);
    };
    auto receive = [&](AVCodecContext *codec, AVFrame *frame, bool video) {
      for (;;) {
        const auto result = avcodec_receive_frame(codec, frame);
        if (result == AVERROR(EAGAIN) || result == AVERROR_EOF)
          return;
        requireAv(result, video ? "Cannot decode video" : "Cannot decode audio");
        if (video)
          videoFrame();
        else
          audioFrame();
        av_frame_unref(frame);
        if (stopped)
          return;
      }
    };
    while (!stopped) {
      const int result = av_read_frame(c.input, c.packet);
      if (result == AVERROR_EOF) {
        requireAv(avcodec_send_packet(c.video, nullptr), "Cannot flush video");
        receive(c.video, c.frame, true);
        if (audioEnabled) {
          try {
            requireAv(avcodec_send_packet(c.audio, nullptr), "Cannot flush audio");
            receive(c.audio, c.audioFrame, false);
          } catch (const std::exception &e) {
            audioError(e);
          }
        }
        if (!framesThisLoop)
          throw std::runtime_error("Video contains no decodable frames");
        if (!waitUntil(loopPosition + frameDuration))
          break;
        requireAv(av_seek_frame(c.input, videoIndex,
                                videoStream->start_time == AV_NOPTS_VALUE ? 0 : videoStream->start_time,
                                AVSEEK_FLAG_BACKWARD),
                  "Cannot loop video");
        avcodec_flush_buffers(c.video);
        if (c.audio)
          avcodec_flush_buffers(c.audio);
        {
          std::lock_guard lock(mutex);
          ++completedLoops;
        }
        firstFrame = true;
        framesThisLoop = 0;
        lastTimestamp = -1;
        continue;
      }
      requireAv(result, "Cannot read video packet");
      const bool video = c.packet->stream_index == videoIndex;
      AVCodecContext *codec = video                                                  ? c.video
                              : c.packet->stream_index == audioIndex && audioEnabled ? c.audio
                                                                                     : nullptr;
      if (codec) {
        try {
          auto *frame = video ? c.frame : c.audioFrame;
          int sent = avcodec_send_packet(codec, c.packet);
          if (sent == AVERROR(EAGAIN)) {
            receive(codec, frame, video);
            sent = avcodec_send_packet(codec, c.packet);
          }
          requireAv(sent, "Cannot submit media packet");
          receive(codec, frame, video);
        } catch (const std::exception &e) {
          if (video)
            throw;
          audioError(e);
        }
      }
      av_packet_unref(c.packet);
    }
  } catch (const std::exception &e) {
    // Devices can open successfully but reject a codec profile on the first
    // packet. Retry with software decoding before rejecting the wallpaper.
    if (!stopped && usedHardware) {
      decode(false);
      return;
    }
    if (!stopped) {
      std::lock_guard lock(mutex);
      failure = e.what();
      notify();
    }
  }
}
} // namespace ballpaper
