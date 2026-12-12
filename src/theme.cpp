#include "theme.h"
#include "theme_model.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <unistd.h>
namespace ballpaper {
bool validHex(const std::string& value) {
  return value.size() == 7 && value[0] == '#' && std::all_of(value.begin() + 1, value.end(),
    [](unsigned char c) { return std::isxdigit(c); });
}
void validatePalette(const Json& palette) {
  if (!palette.contains("colors") || !palette["colors"].is_object() || palette["colors"].empty())
    throw std::runtime_error("Palette has no colour roles");
  for (const auto& entry : palette["colors"].items()) for (const auto* mode : {"light", "dark"}) {
    const auto& value = entry.value().at(mode).at("color");
    if (!value.is_string() || !(validHex(value.get<std::string>()) || (value.get<std::string>().size()==9 && validHex(value.get<std::string>().substr(0,7)) && std::isxdigit(value.get<std::string>()[7]) && std::isxdigit(value.get<std::string>()[8])))) throw std::runtime_error("Invalid palette colour");
  }
}
void selectPaletteMode(Json& palette, const std::string& mode) {
  if (mode != "light" && mode != "dark") throw std::runtime_error("Invalid colour mode");
  validatePalette(palette);
  palette["mode"] = mode; palette["is_dark_mode"] = mode == "dark";
  for (const auto* collection : {"colors", "base16"}) if (palette.contains(collection))
    for (auto& entry : palette[collection].items()) if (entry.value().contains(mode)) entry.value()["default"] = entry.value()[mode];
}
void setPaletteRole(Json& palette, const std::string& role, const std::string& mode, const std::string& color) {
  if (!(validHex(color) || (color.size()==9 && validHex(color.substr(0,7)) && std::isxdigit(color[7]) && std::isxdigit(color[8]))) || (mode != "dark" && mode != "light") || !palette["colors"].contains(role))
    throw std::runtime_error("Enter a colour as #RRGGBB or #RRGGBBAA");
  if(palette.contains("theme")){for(const auto& alias:themeRoleAliases(palette,role))palette["theme"]["overrides"][mode][alias]=color;resolveTheme(palette);return;}
  palette["colors"][role][mode]["color"] = lower(color);
  selectPaletteMode(palette, mode);
}
fs::path palettePath() { return statePath().parent_path() / "palette.json"; }
namespace {
struct PaletteTemporary {
  fs::path path;
  PaletteTemporary() {
    std::string pattern = (fs::temp_directory_path() / "ballpaper-palette-XXXXXX").string();
    if (!mkdtemp(pattern.data())) throw std::runtime_error("Cannot prepare palette workspace");
    path = pattern;
  }
  ~PaletteTemporary() { std::error_code ignored; fs::remove_all(path, ignored); }
};
fs::path userDirectory(const char* variable, const char* fallback) {
  const auto* value = std::getenv(variable);
  if (value && *value) return value;
  const auto* home = std::getenv("HOME");
  if (!home || !*home) throw std::runtime_error("HOME is not set");
  return fs::path(home) / fallback;
}
}
static bool noctaliaScheme(const std::string& value){const auto names=generationSchemes();return std::ranges::find(names,value)!=names.end();}
Json generatePalette(const fs::path& image, const std::string& scheme, const std::atomic_bool* alive) {
  if(noctaliaScheme(scheme))return generateNativePalette(image,scheme,alive);
  if (scheme != "comfort" && scheme != "classic" && scheme != "neon" && scheme != "monochrome")
    throw std::runtime_error("Hellwal style must be comfort, classic, neon or monochrome");
  PaletteTemporary temp;
  auto source = mediaPoster(image, alive);
  // Hellwal's bundled image decoder does not support WebP.
  if (lower(source.extension().string()) == ".webp") {
    const auto png = temp.path / "image.png";
    const auto converted = runTool({"ffmpeg", "-nostdin", "-v", "error", "-threads", "1", "-i", source.string(),
      "-frames:v", "1", "-vf", "scale=1200:1200:force_original_aspect_ratio=decrease", "-threads", "1", png.string()},
      std::chrono::seconds(30), alive);
    if (converted.code) throw std::runtime_error("Could not prepare WebP for Hellwal");
    source = png;
  }
  Json palette{{"generator", "hellwal"}, {"style", scheme}, {"wallpaper", image.string()}};
  for (const auto* mode : {"dark", "light"}) {
    std::vector<std::string> args{"hellwal", "--image", source.string(), "--json", "--no-cache", "--skip-term-colors",
      "--output", temp.path.string(), std::string("--") + mode};
    if (scheme == "comfort") args.push_back("--comfort-mode");
    if (scheme == "neon") args.push_back("--neon-mode");
    if (scheme == "monochrome") { args.push_back("--gray-scale"); args.push_back("1"); }
    const auto result = runTool(args, std::chrono::seconds(30), alive);
    if (result.code) throw std::runtime_error("Hellwal could not generate colours: " + result.error.substr(0, 160));
    const auto raw = Json::parse(result.output);
    for (int i = 0; i < 16; ++i) {
      const auto role = "color" + std::to_string(i);
      palette["colors"][role][mode]["color"] = raw.at("colors").at(role);
    }
  }
  selectPaletteMode(palette, "dark");
  return palette;
}
void applyPalette(const Json& palette, const std::atomic_bool* alive) {
  validatePalette(palette);

  const auto mode = palette.value("mode", "dark");
  if (mode != "dark" && mode != "light") throw std::runtime_error("Invalid colour mode");
  const auto templates = userDirectory("XDG_CONFIG_HOME", ".config") / "hellwal/templates";
  if (!fs::is_directory(templates) || fs::is_empty(templates))
    throw std::runtime_error("Add Hellwal templates to " + templates.string() + " before applying");
  const auto output = userDirectory("XDG_CACHE_HOME", ".cache") / "hellwal";
  fs::create_directories(output);
  PaletteTemporary temp;
  const auto theme = temp.path / "ballpaper.hellwal";
  std::ofstream file(theme);
  for (int i = 0; i < 16; ++i) {
    const auto role = "color" + std::to_string(i);
    const std::vector<std::string> names{"black","red","green","yellow","blue","magenta","cyan","white"};
    const auto key=palette.at("colors").contains("primary")?std::string(i<8?"terminal_normal_":"terminal_bright_")+names[i%8]:role;
    file << "%% " << role << " = " << palette.at("colors").at(key).at(mode).at("color").get<std::string>() << " %%\n";
  }
  file.close();
  if (!file) throw std::runtime_error("Cannot write edited Hellwal palette");
  // No appearance flags: a theme must retain the user's exact edits, including light mode.
  const auto rendered = temp.path / "rendered";
  fs::create_directory(rendered);
  const auto result = runTool({"hellwal", "--theme", theme.string(), "--template-folder", templates.string(),
    "--output", rendered.string(), "--no-cache", "--skip-term-colors", "--quiet"}, std::chrono::seconds(60), alive);
  if (result.code) throw std::runtime_error("Hellwal templates failed: " + result.error.substr(0, 160));
  std::size_t count = 0;
  for (const auto& entry : fs::directory_iterator(templates)) {
    if (!entry.is_regular_file()) continue;
    const auto name = entry.path().filename();
    const auto generated = rendered / name;
    std::ifstream input(generated, std::ios::binary);
    if (!input) throw std::runtime_error("Hellwal did not render template: " + name.string());
    std::string contents((std::istreambuf_iterator<char>(input)), {});
    // Static-theme mode reports the theme filename as 'wallpaper'. Restore the actual source.
    const auto source = palette.at("wallpaper").get<std::string>();
    for (std::size_t pos = 0; (pos = contents.find(theme.string(), pos)) != std::string::npos; pos += source.size())
      contents.replace(pos, theme.string().size(), source);
    std::string staging = (output / ".ballpaper-XXXXXX").string();
    const int fd = mkstemp(staging.data());
    if (fd < 0) throw std::runtime_error("Cannot write Hellwal output");
    close(fd);
    try {
      std::ofstream exported(staging, std::ios::binary); exported << contents; exported.close();
      if (!exported) throw std::runtime_error("Cannot write Hellwal output");
      fs::rename(staging, output / name);
    } catch (...) { fs::remove(staging); throw; }
    ++count;
  }
  if (!count) throw std::runtime_error("No Hellwal template files found");
}
}
