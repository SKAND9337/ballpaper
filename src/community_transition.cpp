#include "community_transition.h"
#include "transition_shaders.h"
#include "community_shaders.h"
#include "render/backend/render_backend.h"
#include "render/core/shader_program.h"
namespace ballpaper {
namespace {
class CommunityProgram final : public RenderExtension {
public:
  std::array<ShaderProgram, 22> shaders;
  void destroy() override { for (auto& shader : shaders) shader.destroy(); }
  void abandon() noexcept override { for (auto& shader : shaders) shader.abandon(); }
  GLuint initialize(int index) {
    auto& shader = shaders.at(index);
    if (shader.isValid()) return shader.id();
    static constexpr std::array sources{
      community::arcane_anomaly,
      community::blood_sweep,
      community::fractal_iris,
      community::ghostly_tear,
      community::rangoli_iris,
      community::vampire_blood_wash,
      community::vine_plait,
      community::witching_hour,
      community::workspace_burn,
      community::workspace_crt_scanline,
      community::workspace_dust_cloud,
      community::workspace_glitch_phase,
      community::workspace_iris,
      community::workspace_melt,
      community::workspace_noctalia_wave,
      community::workspace_sand_collapse,
      community::workspace_shatter,
      community::workspace_tile_gravity,
      community::workspace_transation_vhs_ripple,
      community::workspace_transporter,
      community::workspace_venetian_blinds,
      community::workspace_wipe};
    std::string fragment = transitionFragment;
    fragment += R"(
uniform float umbriel_clamped_progress, umbriel_linear_progress, umbriel_scale;
uniform vec2 umbriel_size;
// Stable event seed avoids noise swimming between frames or changing on redraw.
const vec4 umbriel_random_seed = vec4(0.31, 0.73, 0.47, 0.19);
const int umbriel_palette_count = 0;
vec4 umbriel_palette_at(float t) { return vec4(1.0); }
uniform float umbriel_time;
// The workspace API returns transparent outside a scene. Melt composites the
// incoming image through that alpha as the outgoing image falls off-screen.
bool outside_scene(vec2 at) { return min(at.x, at.y) < 0.0 || max(at.x, at.y) > 1.0; }
vec4 ballpaper_old(vec2 at) { return outside_scene(at) ? vec4(0.0) : fitted(outgoing, previous_size, previous_fit, at); }
vec4 umbriel_sample_incoming(vec2 at) { return outside_scene(at) ? vec4(0.0) : fitted(incoming, current_size, current_fit, at); }
)";
    // VHS is a post-effect over the compositor's moving workspace pair, so supply
    // the same two-image slide here. Other effects reveal the incoming scene themselves.
    if (index == 18) fragment += R"(
vec4 umbriel_sample(vec2 at) {
  float t = progress * progress * (3.0 - 2.0 * progress);
  vec2 old_uv = at - direction * t;
  if (min(old_uv.x, old_uv.y) >= 0.0 && max(old_uv.x, old_uv.y) <= 1.0) return ballpaper_old(old_uv);
  return umbriel_sample_incoming(at + direction * (1.0 - t));
}
)";
    else fragment += "vec4 umbriel_sample(vec2 at) { return ballpaper_old(at); }\n";
    fragment += sources.at(index);
    fragment += R"(
void main() {
  vec4 color = progress <= 0.0 ? ballpaper_old(uv) : progress >= 1.0 ? umbriel_sample_incoming(uv) : animation(uv);
  gl_FragColor = transitionOutput(color);
}
)";
    shader.create(transitionVertex, fragment.c_str()); return shader.id();
  }
};
int fitNumber(const std::string& fit) { return fit == "cover" ? 0 : fit == "contain" ? 1 : fit == "center" ? 3 : 2; }
}
void drawCommunityTransition(const TransitionNode& node, RenderBackend& backend, const CustomDrawContext& c) {
  auto& program = backend.extension<CommunityProgram>();
  const int index = communityTransitionIndex(node.config.effect);
  const auto id = program.initialize(index);
  auto loc = [id](const char* name) { return glGetUniformLocation(id, name); };
  backend.setBlendMode(RenderBlendMode::PremultipliedAlpha); glUseProgram(id);
  glUniform2f(loc("surface_size"), c.surfaceWidth, c.surfaceHeight); glUniform2f(loc("size"), c.width, c.height);
  glUniformMatrix3fv(loc("transform"), 1, GL_FALSE, c.transform.m.data());
  const auto old = node.previous.valid() ? node.previous : node.current;
  glUniform2f(loc("current_size"), node.current.width, node.current.height); glUniform2f(loc("previous_size"), old.width, old.height);
  glUniform2f(loc("pixel_scale"), c.pixelScaleX, c.pixelScaleY);
  glUniform1i(loc("current_fit"), fitNumber(node.mode)); glUniform1i(loc("previous_fit"), fitNumber(node.previousMode));
  glUniform1f(loc("progress"), node.previous.valid() ? node.progress : 1); glUniform1f(loc("opacity"), c.opacity);
  glUniform1i(loc("opaque_stage"), node.opaqueStage);
  glUniform1f(loc("umbriel_clamped_progress"), node.progress);
  glUniform1f(loc("umbriel_linear_progress"), node.progress);
  glUniform1f(loc("umbriel_scale"), c.pixelScaleX);
  glUniform2f(loc("umbriel_size"), c.width, c.height);
  glUniform1f(loc("umbriel_time"), node.progress * node.config.duration / 1000.0F);
  const auto d = effectiveTransitionDirection(node.config.effect, node.config.direction);
  const float x = d == "left" ? -1 : d == "right" ? 1 : 0;
  const float y = d == "up" ? -1 : d == "down" ? 1 : 0;
  glUniform2f(loc("direction"), x, y);
  // Transporter defines positive navigation as beams growing upwards.
  glUniform2f(loc("umbriel_workspace_axis"), x, node.config.effect == "workspace-transporter" ? -y : y);
  glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, node.current.id.value()); glUniform1i(loc("incoming"), 0);
  glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, old.id.value()); glUniform1i(loc("outgoing"), 1);

  const GLfloat points[]{0,0, 1,0, 0,1, 0,1, 1,0, 1,1};
  const auto attr = static_cast<GLuint>(glGetAttribLocation(id, "point"));
  glBindBuffer(GL_ARRAY_BUFFER, 0); glVertexAttribPointer(attr, 2, GL_FLOAT, GL_FALSE, 0, points); glEnableVertexAttribArray(attr);
  glDrawArrays(GL_TRIANGLES, 0, 6); glDisableVertexAttribArray(attr); glActiveTexture(GL_TEXTURE0);
}
}
