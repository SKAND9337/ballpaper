#include "theme_model.h"
#include "theme/palette_generator.h"
#include "theme/image_loader.h"
#include "theme/palette_transform.h"
#include "theme/scheme.h"
#include "theme/builtin_palettes.h"
#include "theme/fixed_palette_json.h"
#include <fstream>
#include <cstdio>
#include <cmath>
#include <algorithm>
namespace ballpaper {
namespace nt = noctalia::theme;
namespace {
constexpr const char *revision = "e5c771ee5f3956628a093ed2b9e2f89224aded33";
std::string hexColour(uint32_t argb) {
  char value[10];
  if ((argb >> 24) == 255)
    std::snprintf(value, sizeof(value), "#%06x", argb & 0xffffff);
  else
    std::snprintf(value, sizeof(value), "#%06x%02x", argb & 0xffffff, argb >> 24);
  return value;
}
Json colours(const nt::GeneratedPalette &p) {
  Json result = Json::object();
  for (const auto &[role, c] : p.dark)
    result[role]["dark"]["color"] = hexColour(c);
  for (const auto &[role, c] : p.light)
    result[role]["light"]["color"] = hexColour(c);
  return result;
}
void check(const std::atomic_bool *alive) {
  if (alive && !*alive)
    throw std::runtime_error("Generation cancelled");
}
nt::GeneratedPalette fromDocument(Json document) {
  auto version = nt::paletteJsonVersion(document);
  if (!version)
    throw std::runtime_error(version.error());
  nt::GeneratedPalette generated;
  for (const auto *mode : {"dark", "light"}) {
    auto data = document.contains(mode)      ? document[mode]
                : document.contains("dark")  ? document["dark"]
                : document.contains("light") ? document["light"]
                                             : document;
    nt::upgradeFixedPaletteModeJson(data, *version);
    nt::FixedPalette fixed;
    for (const auto &field : nt::kFixedPaletteJsonKeys) {
      if (!data.contains(field.jsonKey) || !data[field.jsonKey].is_string())
        throw std::runtime_error("Palette missing required colour: " + std::string(field.jsonKey));
      const auto value = data[field.jsonKey].get<std::string>();
      if (!(validHex(value) || (value.size() == 9 && validHex(value.substr(0, 7)) &&
                                std::isxdigit(value[7]) && std::isxdigit(value[8]))))
        throw std::runtime_error("Invalid imported palette colour");
      fixed.*(field.field) = hex(value);
    }
    auto &tokens = std::string(mode) == "dark" ? generated.dark : generated.light;
    tokens = nt::expandFixedPaletteMode(fixed, std::string(mode) == "dark");
    // Preserve all supplied token values, including roles not consumed by current Noctalia's fixed palette
    // parser.
    for (const auto &[key, value] : data.items())
      if (value.is_string() && value.get<std::string>().starts_with("#")) {
        auto c = hex(value.get<std::string>());
        tokens[key] = (uint32_t(std::lround(c.a * 255)) << 24) | (uint32_t(std::lround(c.r * 255)) << 16) |
                      (uint32_t(std::lround(c.g * 255)) << 8) | uint32_t(std::lround(c.b * 255));
      }
    if (data.contains("terminal")) {
      const auto &term = data["terminal"];
      auto put = [&](std::string role, const Json &value) {
        if (!value.is_string())
          return;
        auto c = hex(value.get<std::string>());
        tokens[role] = 0xff000000 | (uint32_t(std::lround(c.r * 255)) << 16) |
                       (uint32_t(std::lround(c.g * 255)) << 8) | uint32_t(std::lround(c.b * 255));
      };
      for (const auto &key : nt::kTerminalDirectColorTokenKeys)
        if (term.contains(key.jsonKey))
          put(std::string(key.tokenKey), term[key.jsonKey]);
      for (const auto &group : nt::kTerminalAnsiGroupTokenKeys)
        if (term.contains(group.jsonKey))
          for (const auto &key : nt::kTerminalAnsiColorJsonKeys)
            if (term[group.jsonKey].contains(key))
              put(std::string(group.tokenPrefix) + "_" + std::string(key), term[group.jsonKey][key]);
    }
    nt::synthesizeTerminalPaletteTokens(tokens);
  }
  return generated;
}
} // namespace
std::vector<std::string> generationSchemes() {
  std::vector<std::string> out;
  for (auto name : nt::kSchemeNames)
    out.emplace_back(name);
  return out;
}
Json generateNativePalette(const fs::path &image, const std::string &scheme, const std::atomic_bool *alive) {
  check(alive);
  const auto selected = nt::schemeFromString(scheme);
  if (!selected)
    throw std::runtime_error("Unknown native colour scheme: " + scheme);
  auto source = isVideo(image) ? mediaPoster(image, alive) : image;
  auto pixels = nt::loadAndResize(source.string(), *selected);
  if (!pixels)
    throw std::runtime_error(pixels.error());
  check(alive);
  auto result = nt::generate(pixels->rgb, *selected);
  if (!result)
    throw std::runtime_error(result.error());
  check(alive);
  auto palette = makeTheme(
      colours(*result),
      {{"kind", "wallpaper-generated"}, {"identity", themeIdentity(image.string() + scheme)}, {"wallpaper", image.string()}},
      {{"backend", "noctalia-core"},
       {"revision", revision},
       {"scheme", scheme},
       {"parameters", Json::object()},
       {"preprocessing", "112x112, straight RGBA; triangle M3 / box custom; discard alpha after resize"}},
      image.string());
  palette["generator"] = "noctalia-core";
  palette["style"] = scheme;
  return palette;
}
std::vector<std::string> builtinThemeNames() {
  std::vector<std::string> out;
  for (const auto &p : nt::builtinPalettes())
    out.emplace_back(p.name);
  return out;
}
Json builtinTheme(const std::string &name) {
  auto p = nt::findBuiltinPalette(name);
  if (!p)
    throw std::runtime_error("Unavailable built-in palette: " + name);
  return makeTheme(
      colours(nt::expandBuiltinPalette(*p)),
      {{"kind", "builtin"}, {"identity", name}, {"name", name}, {"upstream_revision", revision}});
}
Json importNoctaliaPalette(const fs::path &file, Json source) {
  if (fs::file_size(file) > 4 * 1024 * 1024)
    throw std::runtime_error("Palette file exceeds 4 MiB");
  std::ifstream f(file);
  auto original = Json::parse(f);
  if (original.contains("ballpaper") && original["ballpaper"].value("version", 0) == themeVersion) {
    auto p = upgradeTheme(original["ballpaper"].at("theme"));
    resolveTheme(p);
    return p;
  }
  auto resolved = colours(fromDocument(original));
  for (auto &[role, value] : resolved.items()) {
    if (!value.contains("light"))
      value["light"] = value["dark"];
    if (!value.contains("dark"))
      value["dark"] = value["light"];
  }
  // Keep exact spelling/case of explicitly imported values, not only rounded packed colours.
  for (const auto *mode : {"dark", "light"}) {
    auto data = original.contains(mode)      ? original[mode]
                : original.contains("dark")  ? original["dark"]
                : original.contains("light") ? original["light"]
                                             : original;
    auto version = nt::paletteJsonVersion(original);
    nt::upgradeFixedPaletteModeJson(data, *version);
    for (auto &[role, value] : resolved.items()) {
      Json input;
      if (role.starts_with("terminal_")) {
        const auto suffix = role.substr(9);
        auto term = data.value("terminal", Json::object());
        if (suffix.starts_with("normal_") || suffix.starts_with("bright_")) {
          const auto at = suffix.find('_');
          input = term.value(suffix.substr(0, at), Json::object()).value(suffix.substr(at + 1), Json());
        } else
          input = term.value(suffix, Json());
      } else
        input = data.value(role, Json());
      if (input.is_string())
        value[mode]["color"] = input;
    }
  }
  // Palette metadata is retained in a namespace; configuration/services never enter the theme document.
  for (const auto *key : {"credentials", "password", "token", "api_key", "config", "settings"})
    original.erase(key);
  auto palette = makeTheme(resolved, source);
  palette["theme"]["extensions"]["noctalia"]["palette"] = original;
  return palette;
}
Json resolveNoctaliaParameters(const Json &original, const Json &parameters) {
  if (!parameters.is_object() ||
      (parameters.value("terminal_colors", "") != "standard" && !parameters.value("pure_black_dark", false) &&
       !parameters.value("high_contrast", false)))
    return original;
  nt::GeneratedPalette generated;
  for (const auto *mode : {"dark", "light"}) {
    auto &tokens = std::string(mode) == "dark" ? generated.dark : generated.light;
    for (const auto &[role, value] : original.items()) {
      const auto c = value[mode]["color"].get<std::string>();
      const auto rgb = std::stoul(c.substr(1, 6), nullptr, 16);
      const auto alpha = c.size() == 9 ? std::stoul(c.substr(7, 2), nullptr, 16) : 255;
      tokens[role] = (alpha << 24) | rgb;
    }
  }
  if (parameters.value("terminal_colors", "") == "standard")
    nt::applyStandardTerminalColors(generated);
  if (parameters.value("pure_black_dark", false))
    nt::applyPureBlackDark(generated);
  if (parameters.value("high_contrast", false))
    nt::applyHighContrast(generated);
  auto changed = colours(generated);
  for (auto &[role, value] : changed.items())
    for (const auto *mode : {"dark", "light"}) {
      const auto input = original.value(role, Json::object()).value(mode, Json::object()).value("color", "");
      std::string next = value[mode]["color"];
      auto lower = input;
      std::transform(lower.begin(), lower.end(), lower.begin(),
                     [](unsigned char c) { return std::tolower(c); });
      if (lower == next)
        value[mode]["color"] = input;
    }
  return changed;
}
void applyNoctaliaParameters(Json &palette, const Json &parameters) {
  palette["theme"]["recipe"]["parameters"] = parameters;
  resolveTheme(palette);
}
Json exportNoctaliaPalette(const Json &input) {
  const auto p = upgradeTheme(input);
  Json out = {{"version", 2}, {"name", p["theme"]["source"].value("name", "Ballpaper")}};
  for (const auto *mode : {"dark", "light"})
    for (const auto &[role, value] : p["colors"].items()) {
      if (role.starts_with("color") && role.size() <= 7)
        continue;
      if (!role.starts_with("terminal_")) {
        out[mode][role] = value[mode]["color"];
        continue;
      }
      const auto tail = role.substr(9);
      const auto at = tail.find('_');
      if (tail.starts_with("normal_") || tail.starts_with("bright_"))
        out[mode]["terminal"][tail.substr(0, at)][tail.substr(at + 1)] = value[mode]["color"];
      else
        out[mode]["terminal"][tail] = value[mode]["color"];
    }
  out["ballpaper"] = {{"version", themeVersion}, {"theme", p}};
  return out;
}
Json legacyThemeRoles(const Json &original) {
  Json doc = {{"version", 2}};
  for (const auto *mode : {"dark", "light"}) {
    auto c = [&](int i, const char *fallback) {
      const auto role = "color" + std::to_string(i);
      return original.contains(role) ? original[role][mode]["color"].get<std::string>()
                                     : std::string(fallback);
    };
    doc[mode] = {{"primary", c(4, "#a8c7fa")},         {"on_primary", c(0, "#101318")},
                 {"secondary", c(5, "#b8c4db")},       {"on_secondary", c(0, "#101318")},
                 {"tertiary", c(6, "#b9cbb1")},        {"on_tertiary", c(0, "#101318")},
                 {"error", c(1, "#ffb4ab")},           {"on_error", c(0, "#101318")},
                 {"surface", c(0, "#101318")},         {"surface_container", c(8, "#20252c")},
                 {"on_surface", c(15, "#e3e2e6")},     {"on_surface_variant", c(7, "#c4c6cf")},
                 {"outline_variant", c(8, "#44474e")}, {"hover", c(4, "#a8c7fa")},
                 {"on_hover", c(0, "#101318")}};
    for (int i = 0; i < 16; ++i)
      doc[mode]["terminal"][i < 8 ? "normal" : "bright"][nt::kTerminalAnsiColorJsonKeys[i % 8]] =
          c(i, i == 0 ? "#101318" : "#e3e2e6");
    doc[mode]["terminal"]["background"] = c(0, "#101318");
    doc[mode]["terminal"]["foreground"] = c(15, "#e3e2e6");
  }
  // Fill missing legacy roles while retaining every supplied canonical colour.
  for (const auto *mode : {"dark", "light"}) {
    if (original.contains("primary") && !original.contains("color0"))
      doc[mode].erase("terminal");
    for (const auto &[role, value] : original.items()) {
      if (role.starts_with("terminal_")) {
        const auto tail = role.substr(9);
        const auto at = tail.find('_');
        if (tail.starts_with("normal_") || tail.starts_with("bright_"))
          doc[mode]["terminal"][tail.substr(0, at)][tail.substr(at + 1)] = value[mode]["color"];
        else
          doc[mode]["terminal"][tail] = value[mode]["color"];
      } else
        doc[mode][role] = value[mode]["color"];
    }
  }
  auto result = colours(fromDocument(doc));
  result.update(original);
  return result;
}
} // namespace ballpaper
