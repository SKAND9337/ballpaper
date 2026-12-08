#pragma once
#include "core/poll_source.h"
#include "render/core/async_texture_cache.h"
#include "render/gl_shared_context.h"
#include "render/render_context.h"
#include "wayland/wayland_connection.h"
#include <functional>
#include <csignal>

namespace ballpaper {
class RasterDecoder;
class Runtime {
  struct Bootstrap { Bootstrap(); } bootstrap;
  // Construct before any renderer/cache members can start worker threads.
  struct Signals {
    Signals();
    ~Signals();
    int fd = -1;
    sigset_t previous{};
  } signals;
public:
  Runtime();
  ~Runtime();
  void run(const std::function<bool()>& keepRunning, PollSource* source = nullptr);
  WaylandConnection connection;
  GlSharedContext gl;
  RenderContext renderer;
  AsyncTextureCache textures;
private:
  RasterDecoder* decoder = nullptr;
};
}
