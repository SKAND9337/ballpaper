#include "video.h"
#include "media_stream.h"
#include "runtime.h"
#include "background.h"
#include "transition_shaders.h"
#include "render/backend/render_backend.h"
#include "render/backend/gles_texture_manager.h"
#include "render/core/shader_program.h"
#include "render/scene/custom_draw_node.h"
#include <algorithm>
namespace ballpaper {
namespace {
struct VideoTextures {
  Runtime &runtime;
  GlesTextureManager manager;
  std::array<TextureHandle, 3> planes;
  std::shared_ptr<const VideoFrame> frame;
  explicit VideoTextures(Runtime &runtime) : runtime(runtime) {}
  ~VideoTextures() {
    runtime.gl.makeCurrentSurfaceless();
    manager.cleanup();
  }
  void upload(const std::shared_ptr<const VideoFrame> &next) {
    if (frame && frame->serial == next->serial)
      return;
    if (!runtime.gl.makeCurrentSurfaceless())
      throw std::runtime_error("Cannot upload video frame: graphics context unavailable");
    for (int p = 0; p < 3; ++p) {
      const int width = p ? next->width / 2 : next->width, height = p ? next->height / 2 : next->height;
      bool okay = false;
      if (planes[p].width == width && planes[p].height == height)
        okay = manager.updateSubImage(planes[p], next->planes[p].data(), 0, 0, width, height,
                                      TextureDataFormat::Alpha);
      else
        okay = manager.replace(planes[p], next->planes[p].data(), width, height, TextureDataFormat::Alpha);
      if (!okay)
        throw std::runtime_error("Cannot upload native video texture");
    }
    glFlush();
    frame = next;
  }
};
struct VideoSource {
  MediaStream stream;
  VideoTextures texture;
  VideoSource(Runtime &runtime, const fs::path &path, int maxDimension)
      : stream(path, maxDimension), texture(runtime) {}
};
std::shared_ptr<VideoSource> sourceFor(Runtime &runtime, const fs::path &path) {
  static std::map<std::string, std::weak_ptr<VideoSource>> sources;
  std::erase_if(sources, [](const auto &item) { return item.second.expired(); });
  // In-place edits get a fresh decoder; aliases of the same file share one source.
  const auto key = fs::weakly_canonical(path).string() + ":" + std::to_string(fs::file_size(path)) + ":" +
                   std::to_string(fs::last_write_time(path).time_since_epoch().count());
  if (auto existing = sources[key].lock())
    return existing;
  int dimension = 1920;
  for (const auto &output : runtime.connection.outputs())
    dimension = std::max({dimension, output.width, output.height});
  auto source = std::make_shared<VideoSource>(runtime, path, dimension);
  sources[key] = source;
  return source;
}
class VideoProgram final : public RenderExtension {
public:
  ShaderProgram shader;
  void destroy() override { shader.destroy(); }
  void abandon() noexcept override { shader.abandon(); }
  void initialize() {
    if (shader.isValid())
      return;
    shader.create(transitionVertex, R"(
precision highp float;
uniform sampler2D plane_y, plane_u, plane_v;
uniform vec2 size, image_size, pixel_scale;
uniform float opacity, kr, kb;
uniform bool full_range;
uniform int fit;
varying vec2 uv;
void main(){
  vec2 extent=size;
  if(fit==0)extent=image_size*max(size.x/image_size.x,size.y/image_size.y);
  if(fit==1)extent=image_size*min(size.x/image_size.x,size.y/image_size.y);
  if(fit==3)extent=image_size/pixel_scale;
  vec2 at=(uv-.5)*size/extent+.5;
  if(min(at.x,at.y)<0. || max(at.x,at.y)>1.){gl_FragColor=vec4(16./255.,18./255.,24./255.,1.)*opacity;return;}
  float y=texture2D(plane_y,at).a,u=texture2D(plane_u,at).a-128./255.,v=texture2D(plane_v,at).a-128./255.;
  if(!full_range){y=(y-16./255.)*(255./219.);u*=255./224.;v*=255./224.;}
  float kg=1.-kr-kb;
  vec3 rgb=vec3(y+2.*(1.-kr)*v,y-2.*kb*(1.-kb)/kg*u-2.*kr*(1.-kr)/kg*v,y+2.*(1.-kb)*u);
  gl_FragColor=vec4(clamp(rgb,0.,1.),1.)*opacity;
})");
  }
};
class VideoNode final : public CustomDrawNode {
public:
  VideoTextures *textures = nullptr;
  std::string fit = "cover";
  void draw(RenderBackend &backend, const CustomDrawContext &c) const override {
    if (!textures || !textures->frame)
      return;
    auto &program = backend.extension<VideoProgram>();
    program.initialize();
    const auto id = program.shader.id();
    auto loc = [&](const char *name) { return glGetUniformLocation(id, name); };
    const auto &frame = *textures->frame;
    backend.setBlendMode(RenderBlendMode::PremultipliedAlpha);
    glUseProgram(id);
    glUniform2f(loc("surface_size"), c.surfaceWidth, c.surfaceHeight);
    glUniform2f(loc("size"), c.width, c.height);
    glUniformMatrix3fv(loc("transform"), 1, GL_FALSE, c.transform.m.data());
    const float imageHeight = fit == "center" ? frame.sourceHeight : frame.height;
    glUniform2f(loc("image_size"), imageHeight * frame.aspect, imageHeight);
    glUniform2f(loc("pixel_scale"), c.pixelScaleX, c.pixelScaleY);
    glUniform1f(loc("opacity"), c.opacity);
    glUniform1f(loc("kr"), frame.kr);
    glUniform1f(loc("kb"), frame.kb);
    glUniform1i(loc("full_range"), frame.fullRange);
    glUniform1i(loc("fit"), fit == "cover" ? 0 : fit == "contain" ? 1 : fit == "center" ? 3 : 2);
    const char *uniforms[]{"plane_y", "plane_u", "plane_v"};
    for (int p = 0; p < 3; ++p) {
      glActiveTexture(GL_TEXTURE0 + p);
      glBindTexture(GL_TEXTURE_2D, textures->planes[p].id.value());
      glUniform1i(loc(uniforms[p]), p);
    }
    const GLfloat points[]{0, 0, 1, 0, 0, 1, 0, 1, 1, 0, 1, 1};
    const auto attr = static_cast<GLuint>(glGetAttribLocation(id, "point"));
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(attr, 2, GL_FLOAT, GL_FALSE, 0, points);
    glEnableVertexAttribArray(attr);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDisableVertexAttribArray(attr);
    glActiveTexture(GL_TEXTURE0);
  }
};
} // namespace
struct Video::State {
  Runtime &runtime;
  std::shared_ptr<VideoSource> source;
  std::uint64_t consumer = 0, presented = 0;
  bool paused = false, muted = true, loaded = false;
  int volume = 50;
  std::unique_ptr<VideoTextures> frozen;
  std::shared_ptr<const VideoFrame> pausedFrame;
  RectNode root;
  VideoNode *image = nullptr;
  BackgroundSurface surface;
  State(Runtime &runtime, wl_output *output, const Json &assignment)
      : runtime(runtime), source(sourceFor(runtime, assignment.at("path").get<std::string>())),
        paused(assignment.value("paused", false)), muted(assignment.value("muted", true)),
        volume(assignment.value("volume", 50)), surface(runtime.connection, output) {
    consumer = source->stream.attach(paused);
    source->stream.playback(consumer, paused, muted, volume);
    root.setStyle({.fill = rgbHex(0x101218)});
    root.setClipChildren(true);
    auto node = std::make_unique<VideoNode>();
    image = node.get();
    image->fit = assignment.value("mode", "cover");
    root.addChild(std::move(node));
    surface.setRenderContext(&runtime.renderer);
    surface.setSceneRoot(&root);
    surface.holdFirstFrameUntil([this] { return presented != 0; });
    surface.setConfigureCallback([this](auto, auto) { layout(); });
    surface.setScaleChangedCallback([this](float) { layout(); });
    if (!surface.initialize()) {
      source->stream.detach(consumer);
      throw std::runtime_error("Cannot create native video surface");
    }
  }
  ~State() {
    source->stream.detach(consumer);
    surface.setSceneRoot(nullptr);
  }
  void layout() {
    root.setSize(surface.width(), surface.height());
    image->setSize(surface.width(), surface.height());
    surface.requestRedraw();
  }
  void tick() {
    source->stream.drain();
    auto frame = pausedFrame ? pausedFrame : source->stream.frame();
    if (!frame)
      return;
    if (frame->serial == presented) {
      if (!loaded && surface.width() > 0 && surface.height() > 0) {
        surface.renderNow();
        loaded = true;
      }
      return;
    }
    if (paused) {
      if (!frozen)
        frozen = std::make_unique<VideoTextures>(runtime);
      frozen->upload(frame);
      pausedFrame = frame;
      image->textures = frozen.get();
    } else {
      source->texture.upload(frame);
      image->textures = &source->texture;
    }
    image->markPaintDirty();
    presented = frame->serial;
    surface.requestRedraw();
    if (!loaded && surface.width() > 0 && surface.height() > 0) {
      surface.renderNow();
      loaded = true;
    }
  }
};
Video::Video(Runtime &runtime, const std::string &output, const Json &assignment) {
  const auto &outputs = runtime.connection.outputs();
  const auto at = std::find_if(outputs.begin(), outputs.end(), [&](const auto &candidate) {
    return (candidate.connectorName.empty() ? candidate.interfaceName : candidate.connectorName) == output;
  });
  if (at == outputs.end())
    throw std::runtime_error("Video display disconnected");
  state = std::make_unique<State>(runtime, at->output, assignment);
}
Video::~Video() = default;
void Video::addFds(std::vector<pollfd> &fds) const {
  if (error.empty())
    fds.push_back({state->source->stream.descriptor(), POLLIN, 0});
}
int Video::timeout() const { return !error.empty() || state->loaded ? -1 : 50; }
bool Video::ready() const { return state->loaded && error.empty(); }
bool Video::running() const { return state->surface.isRunning() && error.empty(); }
void Video::tick() {
  if (!error.empty())
    return;
  try {
    error = state->source->stream.status().value("error", "");
    if (error.empty())
      state->tick();
  } catch (const std::exception &e) {
    error = e.what();
  }
}
void Video::control(const std::string &property, const Json &value) {
  if (property == "pause") {
    const bool paused = value.get<bool>();
    if (paused && !state->paused) {
      state->pausedFrame =
          state->image->textures ? state->image->textures->frame : state->source->stream.frame();
      state->presented = 0;
    }
    if (!paused && state->paused) {
      state->pausedFrame.reset();
      state->image->textures = &state->source->texture;
      state->frozen.reset();
      state->presented = 0;
    }
    state->paused = paused;
  } else if (property == "mute")
    state->muted = value.get<bool>();
  else if (property == "volume")
    state->volume = value.get<int>();
  else
    throw std::runtime_error("Unknown video control");
  state->source->stream.playback(state->consumer, state->paused, state->muted, state->volume);
  state->tick();
}
Json Video::status() const { return state->source->stream.status(); }
} // namespace ballpaper
