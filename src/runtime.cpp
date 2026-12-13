#include "runtime.h"
#include "asset_paths.h"
#include "decoder.h"
#include "model.h"
#include "core/application_identity.h"
#include "core/files/resource_paths.h"
#include "core/deferred_call.h"
#include "core/timer_manager.h"
#include "wayland/surface.h"
#include <algorithm>
#include <cerrno>
#include <csignal>
#include <stdexcept>
#include <sys/signalfd.h>
#include <unistd.h>
#include <wayland-client.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif

namespace ballpaper {
Runtime::Bootstrap::Bootstrap() {
#ifdef __GLIBC__
  // Repeated large decodes otherwise raise glibc's adaptive mmap threshold to
  // tens of MiB. Subsequent image buffers then stay in worker arenas after free.
  // Keep large transient pixels independently releasable, before workers start.
  if (!std::getenv("MALLOC_MMAP_THRESHOLD_")) mallopt(M_MMAP_THRESHOLD, 128 * 1024);
#endif
  setApplicationIdentity({"ballpaper", "BALLPAPER"});
  std::vector<fs::path> candidates;
  if (const char* override = std::getenv("BALLPAPER_LIBRARY_ASSETS_DIR"); override && *override) candidates.emplace_back(override);
  else if (const char* legacy = std::getenv("PAPERS_LIBRARY_ASSETS_DIR"); legacy && *legacy) candidates.emplace_back(legacy);
  candidates.push_back(ballpaperAsset("assets/fonts/noctalia-tabler.ttf").parent_path().parent_path());
  for (const auto& assets : candidates) if (fs::is_regular_file(assets / "fonts/noctalia-tabler.ttf")
      && fs::is_regular_file(assets / "fonts/tabler.json")) {
    paths::setAssetRoots({.application = assets, .library = assets}); return;
  }
  throw std::runtime_error("Cannot find Ballpaper's asset bundle beside the installed application");
}
Runtime::Signals::Signals() {
  sigset_t mask;
  sigemptyset(&mask); sigaddset(&mask, SIGINT); sigaddset(&mask, SIGTERM);
  if (pthread_sigmask(SIG_BLOCK, &mask, &previous) != 0) throw std::runtime_error("Could not block termination signals");
  fd = signalfd(-1, &mask, SFD_CLOEXEC | SFD_NONBLOCK);
  if (fd < 0) {
    pthread_sigmask(SIG_SETMASK, &previous, nullptr);
    throw std::runtime_error("Could not create signal descriptor");
  }
}
Runtime::Signals::~Signals() {
  close(fd);
  pthread_sigmask(SIG_SETMASK, &previous, nullptr);
}
Runtime::Runtime() {
  auto raster = std::make_unique<RasterDecoder>(); decoder = raster.get();
  setImageDecoder(std::move(raster));
  if (!connection.connect()) throw std::runtime_error("Cannot connect to Wayland");
  gl.initialize(connection.display());
  renderer.initialize(gl);
  textures.initialize(&gl);
  textures.setMakeCurrentCallback([this] { gl.makeCurrentSurfaceless(); });
  renderer.setAsyncTextureCache(&textures);
}
Runtime::~Runtime() { if (decoder) decoder->active = false; }

void Runtime::run(const std::function<bool()>& keepRunning, PollSource* source) {
  auto* display = connection.display();
#ifdef __GLIBC__
  Timer reclaimDecodedImages;
#endif
  while (keepRunning()) {
    DeferredCall::drainWakeFd();
    for (auto& callback : DeferredCall::takePending()) callback();
    TimerManager::instance().tick();
    connection.repeatTick();
    Surface::drainPendingFrameWork();
    Surface::drainPendingRenders();
    if (!keepRunning()) break;
    while (wl_display_prepare_read(display) != 0) {
      if (wl_display_dispatch_pending(display) < 0) throw std::runtime_error(connection.describeDisplayError());
    }
    short events = POLLIN;
    if (wl_display_flush(display) < 0) {
      if (errno != EAGAIN) { wl_display_cancel_read(display); throw std::runtime_error(connection.describeDisplayError()); }
      events |= POLLOUT;
    }
    std::vector<pollfd> fds{{wl_display_get_fd(display), events, 0}, {signals.fd, POLLIN, 0},
      {DeferredCall::wakeFd(), POLLIN, 0}};
    const auto textureIndex = textures.addPollFds(fds);
    const auto sourceIndex = source ? source->addPollFds(fds) : 0;
    int timeout = TimerManager::instance().pollTimeoutMs();
    const auto combine = [&timeout](int value) { if (value >= 0) timeout = timeout < 0 ? value : std::min(timeout, value); };
    combine(connection.repeatPollTimeoutMs());
    if (source) combine(source->pollTimeoutMs());
    if (Surface::hasPendingFrameWork() || Surface::hasPendingRenders()) timeout = 0;
    const int result = poll(fds.data(), fds.size(), timeout);
    if (result < 0) {
      wl_display_cancel_read(display);
      if (errno == EINTR) continue;
      throw std::runtime_error("Polling Wayland failed");
    }
    if (fds[0].revents & POLLIN) {
      if (wl_display_read_events(display) < 0) throw std::runtime_error(connection.describeDisplayError());
    } else wl_display_cancel_read(display);
    if (fds[0].revents & (POLLERR | POLLHUP)) throw std::runtime_error("Wayland connection closed");
    if (fds[1].revents) {
      signalfd_siginfo info{};
      while (read(signals.fd, &info, sizeof(info)) == sizeof(info)) {}
      break;
    }
    if (wl_display_dispatch_pending(display) < 0) throw std::runtime_error(connection.describeDisplayError());
    textures.dispatch(fds, textureIndex);
#ifdef __GLIBC__
    // Full-resolution decode/resize buffers are temporary, but glibc's worker
    // arenas can keep hundreds of MiB after a gallery or wallpaper has settled.
    // Reclaim free pages once after a burst of image loads, off the frame path.
    if (textureIndex < fds.size() && (fds[textureIndex].revents & POLLIN))
      reclaimDecodedImages.start(std::chrono::seconds(1), [] { malloc_trim(0); });
#endif
    if (source) source->dispatch(fds, sourceIndex);
  }
}
}
