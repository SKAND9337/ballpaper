#include "theme_model.h"
#include "colour_picker.h"
#include <algorithm>
#include <cmath>
#include <ctime>
#include <cstdio>
namespace ballpaper {
std::string themeIdentity(const std::string &text) {
  std::uint64_t hash = 14695981039346656037ULL;
  for (unsigned char c : text) {
    hash ^= c;
    hash *= 1099511628211ULL;
  }
  return std::to_string(hash);
}
std::vector<std::string> themeRoleAliases(const Json &palette, const std::string &role) {
  std::vector<std::string> result{role};
  const std::array names{"black", "red", "green", "yellow", "blue", "magenta", "cyan", "white"};
  for (int i = 0; i < 16; ++i) {
    const auto old = "color" + std::to_string(i),
               canonical = std::string(i < 8 ? "terminal_normal_" : "terminal_bright_") + names[i % 8];
    if (palette["colors"].contains(old) && palette["colors"].contains(canonical)) {
      if (role == old)
        result.push_back(canonical);
      else if (role == canonical)
        result.push_back(old);
    }
  }
  return result;
}
std::string themeRoleGroup(const std::string &role) {
  if (role.starts_with("terminal_") || role.starts_with("color"))
    return "terminal";
  if (role.find("surface") != std::string::npos || role == "background" || role == "on_background" ||
      role == "shadow" || role == "scrim")
    return "surfaces";
  return "accents";
}
Json makeTheme(Json colours, Json source, Json recipe, const std::string &wallpaper) {
  if (!recipe.is_object())
    recipe = Json::object();
  Json p = {{"colors", colours},
            {"wallpaper", wallpaper},
            {"mode", "dark"},
            {"generator", recipe.value("backend", "imported")}};
  p["theme"] = {{"version", themeVersion},
                {"source", source},
                {"recipe", recipe},
                {"original", colours},
                {"adjustments", Json::object()},
                {"overrides", Json::object()},
                {"mode_policy", "dark"},
                {"extensions", Json::object()}};
  selectPaletteMode(p, "dark");
  return p;
}
Json upgradeTheme(Json p) {
  validatePalette(p);
  if (p.contains("theme")) {
    if (p["theme"].value("version", 0) != themeVersion)
      throw std::runtime_error("Unsupported portable theme version");
    return p;
  }
  const auto original = p["colors"];
  p["colors"] = legacyThemeRoles(original);
  p["theme"] = {{"version", themeVersion},
                {"source",
                 {{"kind", p.value("generator", "") == "hellwal" && !p.value("wallpaper", "").empty()
                               ? "wallpaper-generated"
                               : "custom"},
                  {"identity", themeIdentity(original.dump())},
                  {"name", p.value("name", "")}}},
                {"recipe",
                 {{"backend", p.value("generator", "legacy")},
                  {"scheme", p.value("style", "")},
                  {"revision", "legacy"}}},
                {"original", p["colors"]},
                {"adjustments", Json::object()},
                {"overrides", Json::object()},
                {"mode_policy", p.value("mode", "dark")},
                {"extensions", {{"ballpaper_legacy", {{"original_colours", original}}}}}};
  selectPaletteMode(p, p.value("mode", "dark"));
  return p;
}
namespace {
std::string adjust(std::string colour, const Json &values) {
  if (values.empty())
    return colour;
  const double hue = values.value("hue", 0.), sat = values.value("saturation", 100.),
               brightness = values.value("brightness", 100.), contrast = values.value("contrast", 100.);
  if (hue == 0 && sat == 100 && brightness == 100 && contrast == 100)
    return colour;
  auto c = hsvFromHex(colour.substr(0, 7));
  c.hue = std::fmod(c.hue + float(hue / 360) + 2, 1.F);
  c.saturation *= sat / 100;
  c.value *= brightness / 100;
  auto rgb = hsvToHex(c);
  unsigned channels[3];
  for (int i = 0; i < 3; ++i) {
    double x = std::stoi(rgb.substr(1 + 2 * i, 2), nullptr, 16) / 255.;
    channels[i] = std::lround(std::clamp((x - .5) * contrast / 100 + .5, 0., 1.) * 255);
  }
  char result[8];
  std::snprintf(result, sizeof(result), "#%02x%02x%02x", channels[0], channels[1], channels[2]);
  return std::string(result) + (colour.size() == 9 ? colour.substr(7) : "");
}
void validateVariant(const std::string &mode) {
  if (mode != "dark" && mode != "light")
    throw std::runtime_error("Choose light or dark variant");
}
} // namespace
void resolveTheme(Json &p) {
  p = upgradeTheme(std::move(p));
  auto &theme = p["theme"];
  p["colors"] =
      resolveNoctaliaParameters(theme.at("original"), theme["recipe"].value("parameters", Json::object()));
  for (auto &[role, value] : p["colors"].items())
    for (const auto *mode : {"dark", "light"}) {
      auto colour = value[mode]["color"].get<std::string>();
      const auto settings = theme["adjustments"].value(mode, Json::object());
      for (const auto &scope : {std::string("all"), "group:" + themeRoleGroup(role), "role:" + role})
        colour = adjust(colour, settings.value(scope, Json::object()));
      if (theme["overrides"].contains(mode) && theme["overrides"][mode].contains(role))
        colour = theme["overrides"][mode][role];
      value[mode]["color"] = colour;
    }
  selectPaletteMode(p, p.value("mode", "dark"));
}
void setThemeAdjustment(Json &p, const std::string &mode, const std::string &scope, const Json &values) {
  validateVariant(mode);
  if (scope != "all" && scope != "group:surfaces" && scope != "group:accents" && scope != "group:terminal" &&
      !(scope.starts_with("role:") && p["colors"].contains(scope.substr(5))))
    throw std::runtime_error("Invalid adjustment scope");
  if (!values.is_object())
    throw std::runtime_error("Expected adjustment object");
  for (const auto &[key, value] : values.items())
    if (!value.is_number() || !std::isfinite(value.get<double>()) ||
        (key == "hue" ? (value.get<double>() < -180 || value.get<double>() > 180)
                      : (key != "saturation" && key != "brightness" && key != "contrast") ||
                            value.get<double>() < 0 || value.get<double>() > 200))
      throw std::runtime_error("Invalid palette adjustment");
  p = upgradeTheme(std::move(p));
  if (scope.starts_with("role:")) {
    for (const auto &alias : themeRoleAliases(p, scope.substr(5)))
      p["theme"]["adjustments"][mode]["role:" + alias] = values;
  } else
    p["theme"]["adjustments"][mode][scope] = values;
  resolveTheme(p);
}
void resetThemeRole(Json &p, const std::string &mode, const std::string &role) {
  validateVariant(mode);
  p = upgradeTheme(std::move(p));
  for (const auto &alias : themeRoleAliases(p, role)) {
    if (p["theme"]["overrides"].contains(mode))
      p["theme"]["overrides"][mode].erase(alias);
    if (p["theme"]["adjustments"].contains(mode))
      p["theme"]["adjustments"][mode].erase("role:" + alias);
  }
  resolveTheme(p);
}
void resetThemeAdjustments(Json &p, const std::string &mode, const std::string &scope) {
  validateVariant(mode);
  p = upgradeTheme(std::move(p));
  if (scope == "*")
    p["theme"]["adjustments"][mode] = Json::object();
  else if (p["theme"]["adjustments"].contains(mode)) {
    if (scope.starts_with("role:")) {
      for (const auto &alias : themeRoleAliases(p, scope.substr(5)))
        p["theme"]["adjustments"][mode].erase("role:" + alias);
    } else
      p["theme"]["adjustments"][mode].erase(scope);
  }
  resolveTheme(p);
}
void regenerateTheme(Json &p, Json replacement) {
  p = upgradeTheme(std::move(p));
  replacement = upgradeTheme(std::move(replacement));
  // Original colours remain available as the previous generation; overrides and scoped transforms survive.
  replacement["theme"]["extensions"]["previous_generation"] = {{"original", p["theme"]["original"]},
                                                               {"recipe", p["theme"]["recipe"]},
                                                               {"source", p["theme"]["source"]}};
  replacement["theme"]["recipe"]["parameters"] = p["theme"]["recipe"].value("parameters", Json::object());
  replacement["theme"]["adjustments"] = p["theme"]["adjustments"];
  replacement["theme"]["overrides"] = p["theme"]["overrides"];
  replacement["theme"]["mode_policy"] = p["theme"]["mode_policy"];
  for (const auto &[role, value] : p["theme"]["original"].items())
    if (!replacement["theme"]["original"].contains(role))
      replacement["theme"]["original"][role] = value;
  p = std::move(replacement);
  resolveTheme(p);
}
std::string themeMode(const std::string &policy) {
  if (policy == "dark" || policy == "light")
    return policy;
  if (policy != "auto")
    throw std::runtime_error("Mode policy must be dark, light or auto");
  auto now = std::time(nullptr);
  std::tm local{};
  localtime_r(&now, &local);
  return local.tm_hour >= 7 && local.tm_hour < 19 ? "light" : "dark";
}
void setThemePolicy(Json &p, const std::string &policy) {
  const auto mode = themeMode(policy);
  p = upgradeTheme(std::move(p));
  p["theme"]["mode_policy"] = policy;
  selectPaletteMode(p, mode);
}
double colourContrast(const std::string &foreground, const std::string &background) {
  auto channels = [](const std::string &colour) {
    std::array<double, 4> c{0, 0, 0, 1};
    for (int i = 0; i < 3; ++i)
      c[i] = std::stoi(colour.substr(1 + 2 * i, 2), nullptr, 16) / 255.;
    if (colour.size() == 9)
      c[3] = std::stoi(colour.substr(7, 2), nullptr, 16) / 255.;
    return c;
  };
  auto fg = channels(foreground), bg = channels(background);
  for (int i = 0; i < 3; ++i)
    fg[i] = fg[i] * fg[3] + bg[i] * (1 - fg[3]);
  auto lum = [](auto c) {
    double y = 0;
    for (int i = 0; i < 3; ++i)
      y += (c[i] <= .04045 ? c[i] / 12.92 : std::pow((c[i] + .055) / 1.055, 2.4)) * (i == 0   ? .2126
                                                                                     : i == 1 ? .7152
                                                                                              : .0722);
    return y;
  };
  const auto a = lum(fg), b = lum(bg);
  return (std::max(a, b) + .05) / (std::min(a, b) + .05);
}
void improveThemeContrast(Json &p, const std::string &mode, const std::string &foreground,
                          const std::string &background, double minimum) {
  if (!p["colors"].contains(foreground) || !p["colors"].contains(background))
    throw std::runtime_error("Unknown contrast role");
  const std::string fg = p["colors"][foreground][mode]["color"], bg = p["colors"][background][mode]["color"];
  if (colourContrast(fg, bg) >= minimum)
    return;
  const std::string end =
      colourContrast("#ffffff", bg) > colourContrast("#000000", bg) ? "#ffffff" : "#000000";
  for (int step = 1; step <= 255; ++step) {
    unsigned c[3];
    for (int i = 0; i < 3; ++i)
      c[i] = std::lround(std::stoi(fg.substr(1 + i * 2, 2), nullptr, 16) * (1 - step / 255.) +
                         std::stoi(end.substr(1 + i * 2, 2), nullptr, 16) * step / 255.);
    char hex[8];
    std::snprintf(hex, 8, "#%02x%02x%02x", c[0], c[1], c[2]);
    if (colourContrast(hex, bg) >= minimum || step == 255) {
      setPaletteRole(p, foreground, mode, hex);
      return;
    }
  }
}
bool themeEdited(const Json &p) {
  if (!p.contains("theme"))
    return false;
  for (const auto &[mode, roles] : p["theme"]["overrides"].items())
    if (!roles.empty())
      return true;
  for (const auto &[mode, scopes] : p["theme"]["adjustments"].items())
    for (const auto &[scope, values] : scopes.items())
      for (const auto &[key, value] : values.items())
        if (value != (key == "hue" ? 0 : 100))
          return true;
  return false;
}
void ThemeHistory::remember(const Json &value) {
  if (past.empty() || past.back() != value) {
    past.push_back(value);
    if (past.size() > 64)
      past.erase(past.begin());
  }
  future.clear();
}
bool ThemeHistory::undo(Json &value) {
  if (past.empty())
    return false;
  future.push_back(value);
  value = std::move(past.back());
  past.pop_back();
  return true;
}
bool ThemeHistory::redo(Json &value) {
  if (future.empty())
    return false;
  past.push_back(value);
  value = std::move(future.back());
  future.pop_back();
  return true;
}
} // namespace ballpaper
