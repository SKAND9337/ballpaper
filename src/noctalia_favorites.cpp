#include "noctalia_favorites.h"
#include <toml++/toml.hpp>
#include <cctype>
#include <cstdlib>

namespace ballpaper {
namespace {
// Match Noctalia's portable favourite paths without invoking a shell.
std::string expandPath(std::string_view input) {
  std::string result;
  for (std::size_t i = 0; i < input.size();) {
    if (input[i] == '$' && i + 1 < input.size()) {
      std::size_t begin = i + 1, end = begin;
      if (input[begin] == '{') {
        ++begin; end = input.find('}', begin);
        if (end == std::string_view::npos) { result += input[i++]; continue; }
        i = end + 1;
      } else if (std::isalpha(static_cast<unsigned char>(input[begin])) || input[begin] == '_') {
        while (end < input.size() && (std::isalnum(static_cast<unsigned char>(input[end])) || input[end] == '_')) ++end;
        i = end;
      } else { result += input[i++]; continue; }
      if (const auto* value = std::getenv(std::string(input.substr(begin, end - begin)).c_str())) result += value;
    } else result += input[i++];
  }
  if (result == "~" || result.starts_with("~/")) {
    if (const auto* home = std::getenv("HOME")) result.replace(0, 1, home);
  }
  return result;
}
std::string message(const std::vector<std::string>& args, const std::atomic_bool* alive) {
  const auto reply = runTool(args, std::chrono::seconds(5), alive);
  if (reply.code || reply.output.starts_with("error:"))
    throw std::runtime_error("Noctalia saved palette: " + (reply.error + reply.output).substr(0, 220));
  return reply.output;
}
}
std::optional<NoctaliaFavorite> parseNoctaliaFavorite(const std::string& input, const fs::path& wallpaper) {
  const auto data = toml::parse(input);
  const auto favorites = data["wallpaper"]["favorite"];
  if (!favorites) return std::nullopt;
  const auto* entries = favorites.as_array();
  if (!entries) throw std::runtime_error("Noctalia returned an invalid favourites list");
  const auto requested = fs::absolute(wallpaper).lexically_normal();
  for (const auto& node : *entries) {
    const auto* table = node.as_table();
    if (!table) throw std::runtime_error("Noctalia returned an invalid favourite");
    const auto& entry = *table;
    const auto path = expandPath(entry["path"].value_or(std::string{}));
    if (path.empty() || path.starts_with("color:")) continue;
    std::error_code error;
    if (fs::absolute(path).lexically_normal() != requested && !fs::equivalent(path, requested, error)) continue;
    const auto source = entry["palette_source"].value_or(std::string{});
    if (source.empty()) return std::nullopt; // A plain bookmark has no palette to restore.
    if (source == "wallpaper")
      throw std::runtime_error("Noctalia favourite uses wallpaper-generated colours; saved palette following supports built-in, community and custom palettes");
    const auto key = source == "builtin" ? "builtin_palette" : source == "community" ? "community_palette" : source == "custom" ? "custom_palette" : "";
    if (!*key) throw std::runtime_error("Unknown Noctalia favourite palette source: " + source);
    const auto palette = entry[key].value_or(std::string{});
    if (palette.empty()) return std::nullopt;
    const auto mode = entry["theme_mode"].value_or(std::string{});
    if (!mode.empty() && mode != "dark" && mode != "light" && mode != "auto")
      throw std::runtime_error("Invalid Noctalia favourite theme mode");
    return NoctaliaFavorite{source, palette, mode};
  }
  return std::nullopt;
}
std::optional<NoctaliaFavorite> loadNoctaliaFavorite(const fs::path& wallpaper, const std::atomic_bool* alive) {
  // config-get serializes only regular schema fields, omitting wallpaper favourites.
  // Let Noctalia merge its config fragments and state/settings.toml for us.
  const auto reply = runTool({"noctalia", "config", "export", "merged", "--credentials", "omit"}, std::chrono::seconds(5), alive);
  if (reply.code || reply.output.starts_with("error:"))
    throw std::runtime_error("Cannot read Noctalia favourites. Native Noctalia with config export support is required. " + reply.error.substr(0, 160));
  return parseNoctaliaFavorite(reply.output, wallpaper);
}
void applyNoctaliaFavorite(const NoctaliaFavorite& preset, const std::atomic_bool* alive,
                          const std::function<bool()>& current) {
  if (!current()) return;
  message({"noctalia", "msg", "color-scheme-set", preset.source, preset.palette}, alive);
  if (!preset.mode.empty() && current()) message({"noctalia", "msg", "theme-mode-set", preset.mode}, alive);
}
}
