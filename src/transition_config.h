#pragma once
#include "model.h"
#include <array>
#include <string_view>
namespace ballpaper {
inline constexpr std::array<std::string_view, 30> transitionEffects{"instant", "crossfade", "slide", "wipe", "dissolve", "sunlit-arcade", "slat-turn", "photo-cutout", "arcane-anomaly", "blood-sweep", "fractal-iris", "ghostly-tear", "rangoli-iris", "vampire-blood-wash", "vine-plait", "witching-hour", "workspace-burn", "workspace-crt-scanline", "workspace-dust-cloud", "workspace-glitch-phase", "workspace-iris", "workspace-melt", "workspace-noctalia-wave", "workspace-sand-collapse", "workspace-shatter", "workspace-tile-gravity", "workspace-transation-vhs-ripple", "workspace-transporter", "workspace-venetian-blinds", "workspace-wipe"};
inline constexpr std::array<std::string_view, 30> transitionLabels{"Instant", "Crossfade", "Slide", "Wipe", "Dissolve", "Sunlit arcade", "Spinning slats", "Photo cutout", "The Anomaly", "Blood Sweep", "Fractal Iris", "Ghostly Tear", "Rangoli Iris", "Vampire Blood Wash", "Vine Plait", "Witching Hour", "Burn", "CRT Scanline", "Dust Cloud", "Glitch Phase", "Iris", "Melt", "Noctalia Wave", "Sand Collapse", "Shatter", "Tile Gravity", "VHS Ripple", "Transporter", "Venetian Blinds", "Workspace wipe"};
inline bool isStudioTransition(std::string_view effect) { return effect == "sunlit-arcade" || effect == "slat-turn" || effect == "photo-cutout"; }
inline int studioDuration(std::string_view effect) { return effect == "sunlit-arcade" ? 3100 : 3400; }
inline int communityTransitionIndex(std::string_view effect) {
  for (std::size_t i = 8; i < transitionEffects.size(); ++i)
    if (transitionEffects[i] == effect) return static_cast<int>(i - 8);
  return -1;
}
inline int communityDuration(std::string_view effect) {
  constexpr std::array durations{1050, 700, 1100, 1200, 1200, 1400, 2600, 1100, 1000, 800, 1400, 1100, 1800, 1200, 1400, 1400, 1200, 1400, 600, 1400, 1000, 500};
  const int i = communityTransitionIndex(effect);
  return i >= 0 ? durations[i] : 300;
}
inline constexpr std::array<std::string_view, 4> transitionDirections{"left", "right", "up", "down"};
// Match the shader's native choreography, rather than promising arbitrary rotation.
enum class TransitionMotion { Fixed, Falling, Vertical, Cardinal };
inline TransitionMotion transitionMotion(std::string_view effect) {
  if (effect == "workspace-shatter" || effect == "workspace-tile-gravity" || effect == "workspace-sand-collapse")
    return TransitionMotion::Falling;
  if (effect == "blood-sweep" || effect == "vampire-blood-wash" || effect == "vine-plait" ||
      effect == "workspace-crt-scanline" || effect == "workspace-noctalia-wave" ||
      effect == "workspace-transporter" || effect == "workspace-venetian-blinds")
    return TransitionMotion::Vertical;
  if (effect.starts_with("custom-") || effect == "slide" || effect == "wipe" || effect == "workspace-burn" ||
      effect == "workspace-melt" || effect == "witching-hour" || effect == "workspace-wipe" ||
      effect == "workspace-transation-vhs-ripple") return TransitionMotion::Cardinal;
  return TransitionMotion::Fixed;
}
inline std::string_view defaultTransitionDirection(std::string_view effect) {
  if (effect == "workspace-transporter") return "up"; // Beams grow from the bottom in the original.
  return communityTransitionIndex(effect) >= 0 ? "down" : "left";
}
inline std::string_view effectiveTransitionDirection(std::string_view effect, std::string_view requested) {
  const auto motion = transitionMotion(effect);
  if (motion == TransitionMotion::Fixed || motion == TransitionMotion::Falling ||
      (motion == TransitionMotion::Vertical && requested != "up" && requested != "down"))
    return defaultTransitionDirection(effect);
  return requested;
}
struct TransitionConfig {
  std::string effect = "crossfade", direction = "left";
  int duration = 300, interval = 3000; // Milliseconds; interval is the settled preview dwell.
  int revealStart = 70, revealDuration = 900; // Percent of effect duration, then fade milliseconds.
  std::string shader; // Resolved at load/configure time; never stored in transitions.json.
  bool operator==(const TransitionConfig&) const = default;
};
fs::path transitionConfigPath();
void validateTransitionConfig(const TransitionConfig& config);
TransitionConfig resolveTransitionConfig(TransitionConfig);
TransitionConfig loadTransitionConfig();
void saveTransitionConfig(const TransitionConfig& config);
}
