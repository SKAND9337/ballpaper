#include "noctalia_transfer.h"
#include "palette_library.h"
#include "settings.h"
#include "library.h"
#include "ipc.h"
#include <toml++/toml.hpp>
#include <fstream>
#include <sstream>
#include <set>
#include <algorithm>
#include <cstdlib>
namespace ballpaper {
namespace {
void check(const std::atomic_bool *alive) {
  if (alive && !*alive)
    throw std::runtime_error("Import/export cancelled");
}
fs::path root(const char *special, const char *xdg, const char *fallback) {
  if (auto v = std::getenv(special); v && *v)
    return fs::path(v) / "noctalia";
  if (auto v = std::getenv(xdg); v && *v)
    return fs::path(v) / "noctalia";
  return fs::path(std::getenv("HOME")) / fallback / "noctalia";
}
fs::path registryPath() { return configDirectory() / "theme-associations.json"; }
Json registry() {
  if (!fs::exists(registryPath()))
    return {{"version", 1}, {"associations", Json::object()}};
  std::ifstream f(registryPath());
  auto data = Json::parse(f);
  if (data.value("version", 0) != 1)
    throw std::runtime_error("Unknown association version");
  return data;
}
Json tomlText(const std::string &s) {
  std::ostringstream out;
  out << toml::json_formatter(toml::parse(s));
  return Json::parse(out.str());
}
void merge(Json &base, const Json &overlay) {
  for (const auto &[key, value] : overlay.items()) {
    if (value.is_object() && base.contains(key) && base[key].is_object())
      merge(base[key], value);
    else
      base[key] = value;
  }
}
std::string expand(std::string value) {
  if (value == "~" || value.starts_with("~/"))
    value.replace(0, 1, std::getenv("HOME"));
  for (std::size_t i = 0; i < value.size();) {
    if (value[i] != '$') {
      ++i;
      continue;
    }
    auto begin = i + 1, end = begin;
    bool brace = begin < value.size() && value[begin] == '{';
    if (brace) {
      ++begin;
      end = value.find('}', begin);
      if (end == std::string::npos)
        break;
    } else
      while (end < value.size() &&
             (std::isalnum(static_cast<unsigned char>(value[end])) || value[end] == '_'))
        ++end;
    const auto name = value.substr(begin, end - begin);
    const char *replacement = std::getenv(name.c_str());
    if (!replacement) {
      i = end + (brace ? 1 : 0);
      continue;
    }
    value.replace(i, end + (brace ? 1 : 0) - i, replacement);
    i += std::char_traits<char>::length(replacement);
  }
  return value;
}
std::vector<fs::path> tomls(const fs::path &dir) {
  std::vector<fs::path> paths;
  if (fs::is_directory(dir))
    for (const auto &p : fs::directory_iterator(dir))
      if (p.is_regular_file() && p.path().extension() == ".toml")
        paths.push_back(p.path());
  std::sort(paths.begin(), paths.end());
  return paths;
}
struct ConfigReader {
  std::set<fs::path> seen;
  Json issues = Json::array();
  std::map<fs::path, Json> memory;
  bool memoryOnly = false;
  std::vector<fs::path> paths(const fs::path &dir) {
    if (!memoryOnly)
      return tomls(dir);
    std::vector<fs::path> result;
    for (const auto &[path, value] : memory)
      if (path.parent_path() == dir.lexically_normal())
        result.push_back(path);
    return result;
  }
  Json body(const fs::path &path) {
    return memoryOnly ? memory.at(path.lexically_normal()) : readSettings(path);
  }
  Json file(const fs::path &path, int depth = 0) {
    if (depth > 32)
      throw std::runtime_error("Noctalia include depth exceeds 32");
    if (memoryOnly ? !memory.contains(path.lexically_normal()) : !fs::exists(path)) {
      issues.push_back("Missing config include: " + path.string());
      return Json::object();
    }
    const auto key = memoryOnly ? path.lexically_normal() : fs::weakly_canonical(path);
    if (!seen.insert(key).second)
      return Json::object();
    if (!memoryOnly && fs::file_size(path) > 8 * 1024 * 1024)
      throw std::runtime_error("Configuration file too large");
    auto body = this->body(path);
    Json result = Json::object();
    for (const auto &entry : body.value("include", Json::object()).value("files", Json::array())) {
      fs::path target = expand(entry.get<std::string>());
      if (target.is_relative())
        target = path.parent_path() / target;
      if (memoryOnly ? !paths(target).empty() : fs::is_directory(target)) {
        for (const auto &p : paths(target))
          merge(result, file(p, depth + 1));
      } else
        merge(result, file(target, depth + 1));
    }
    body.erase("include");
    merge(result, body);
    return result;
  }
  Json directory(const fs::path &dir) {
    auto roots = paths(dir);
    bool explicitRoots = false;
    for (const auto &p : roots)
      if (!body(p).value("include", Json::object()).value("autoload", true))
        explicitRoots = true;
    Json result = Json::object();
    for (const auto &p : roots)
      if (!explicitRoots || !body(p).value("include", Json::object()).value("autoload", true))
        merge(result, file(p));
    return result;
  }
};
Json safeFavorite(const Json &in) {
  Json out = Json::object();
  for (const auto *key : {"path", "palette_source", "builtin_palette", "community_palette", "custom_palette",
                          "wallpaper_scheme", "theme_mode"})
    if (in.contains(key))
      out[key] = in[key];
  return out;
}
std::string encoded(const std::string &name) {
  std::string s;
  const char *hex = "0123456789ABCDEF";
  for (unsigned char c : name)
    if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
      s += c;
    else {
      s += '%';
      s += hex[c >> 4];
      s += hex[c & 15];
    }
  return s;
}
std::string decodedName(const std::string &name) {
  std::string result;
  for (std::size_t i = 0; i < name.size(); ++i) {
    if (name[i] == '%' && i + 2 < name.size() && std::isxdigit(static_cast<unsigned char>(name[i + 1])) &&
        std::isxdigit(static_cast<unsigned char>(name[i + 2]))) {
      result += char(std::stoi(name.substr(i + 1, 2), nullptr, 16));
      i += 2;
    } else
      result += name[i];
  }
  return result;
}
fs::path relocate(fs::path path, const ThemeImportOptions &opts) {
  for (const auto &[a, b] : opts.relocate) {
    auto relative = path.lexically_relative(fs::absolute(a));
    if (!relative.empty() && *relative.begin() != "..")
      return fs::absolute(b) / relative;
  }
  return path;
}
std::string saveImported(Json &palette, std::string name, const std::string &origin) {
  if (name.empty())
    name = "Imported theme";
  if (name.size() > 90)
    name.resize(90);
  palette["theme"]["extensions"]["import_identity"] = origin;
  const auto names = listNamedPalettes().get<std::vector<std::string>>();
  for (const auto &existing : names) {
    auto p = loadNamedPalette(existing);
    if (p["theme"]["extensions"].value("import_identity", "") == origin)
      return existing;
  }
  auto chosen = name;
  for (int i = 2; std::ranges::find(names, chosen) != names.end(); ++i)
    chosen = name + " (import " + std::to_string(i) + ")";
  saveNamedPalette(chosen, palette);
  return chosen;
}
} // namespace
fs::path noctaliaConfigDirectory() { return root("NOCTALIA_CONFIG_HOME", "XDG_CONFIG_HOME", ".config"); }
fs::path noctaliaStateDirectory() { return root("NOCTALIA_STATE_HOME", "XDG_STATE_HOME", ".local/state"); }
Json importedThemeAssociations() { return registry(); }
Json importNoctaliaThemes(const ThemeImportOptions &opts, const std::atomic_bool *alive) {
  fs::create_directories(configDirectory());
  SessionLock lock((configDirectory() / "theme-import.lock").string());
  if (!lock.acquired())
    throw std::runtime_error("Another theme import is running");
  auto stored = registry();
  Json report = {
      {"imported", 0}, {"repeated", 0}, {"issues", Json::array()}, {"associations", Json::array()}};
  fs::path config = opts.source.empty() ? noctaliaConfigDirectory() : fs::absolute(opts.source),
           state = opts.state.empty() ? noctaliaStateDirectory() : fs::absolute(opts.state);
  Json merged = Json::object(), bundle;
  ConfigReader reader;
  if (fs::is_regular_file(config) && config.extension() == ".json") {
    auto data = Json::parse(std::ifstream(config));
    if (data.contains("associations") && data.contains("version"))
      bundle = data;
  }
  if (fs::is_directory(config) && fs::exists(config / "ballpaper-themes.json")) {
    std::ifstream f(config / "ballpaper-themes.json");
    bundle = Json::parse(f);
  }
  if (!opts.source.empty() && fs::is_directory(config)) {
    if (fs::is_directory(config / "config")) {
      if (opts.state.empty())
        state = config / "state";
      config /= "config";
    } else if (opts.state.empty())
      state = fs::weakly_canonical(config) == fs::weakly_canonical(noctaliaConfigDirectory())
                  ? noctaliaStateDirectory()
                  : config / "state";
  }
  if (!bundle.is_null()) {
    if (bundle.value("version", 0) != 1)
      throw std::runtime_error("Unsupported theme bundle version");
    // Keep the JSON alive while its items proxy is iterated, including on GCC 14.
    const auto named = bundle.value("named", Json::object());
    for (const auto &[name, value] : named.items()) {
      check(alive);
      auto p = upgradeTheme(value);
      saveImported(p, name,
                   themeIdentity(name + p["theme"]["original"].dump() + p["theme"]["source"].dump()));
    }
    for (const auto &[id, association] : bundle.at("associations").items()) {
      check(alive);
      auto row = association;
      auto originalPath =
          fs::path(expand(row.value("export_path", row.at("portable_path").get<std::string>())));
      if (originalPath.is_relative())
        originalPath = row.at("resolved_path").get<std::string>();
      const auto path = relocate(originalPath, opts);
      row["resolved_path"] = path.string();
      if (path != originalPath)
        row["export_path"] = path.string();
      row["missing_wallpaper"] = !fs::exists(path);
      if (row.contains("theme")) {
        auto p = upgradeTheme(row["theme"]);
        p["wallpaper"] = path.string();
        const auto identity = themeIdentity(p["theme"]["original"].dump() + p["theme"]["source"].dump());
        const auto requestedName = row.value("palette_name", "Imported theme");
        bool reused = false;
        try {
          auto named = loadNamedPalette(requestedName);
          reused = named["theme"]["original"] == p["theme"]["original"] &&
                   named["theme"]["adjustments"] == p["theme"]["adjustments"] &&
                   named["theme"]["overrides"] == p["theme"]["overrides"];
        } catch (const std::exception &) {
        }
        row["palette_name"] = reused ? requestedName : saveImported(p, requestedName, identity);
        row.erase("theme");
        if (!loadWallpaperPalette(path))
          saveWallpaperPalette(path, p);
        else
          report["issues"].push_back("Kept existing association: " + path.string());
      }
      if (row.value("favorite", false))
        editLibraryAnnotation(path, {{"favorite", true}});
      const auto key = themeIdentity(path.string());
      if (stored["associations"].contains(key) && stored["associations"][key] == row)
        report["repeated"] = report["repeated"].get<int>() + 1;
      else {
        stored["associations"][key] = row;
        report["imported"] = report["imported"].get<int>() + 1;
      }
      report["associations"].push_back(row);
    }
    writeState(registryPath(), stored);
    return report;
  }
  if (fs::is_regular_file(config)) {
    auto data = config.extension() == ".json" ? Json::parse(std::ifstream(config)) : readSettings(config);
    if (data.contains("merged"))
      merged = data["merged"];
    else if (data.contains("config_sources")) {
      auto sources = data["config_sources"];
      std::sort(sources.begin(), sources.end(), [](const Json &a, const Json &b) {
        return a.value("load_order", 0) < b.value("load_order", 0);
      });
      reader.memoryOnly = true;
      std::vector<fs::path> directories;
      for (const auto &row : sources) {
        fs::path path = row.value("path", row.value("relative_path", "config.toml"));
        path = path.lexically_normal();
        reader.memory[path] = tomlText(row.value("content", ""));
        if (std::ranges::find(directories, path.parent_path()) == directories.end())
          directories.push_back(path.parent_path());
      }
      for (const auto &dir : directories)
        merge(merged, reader.directory(dir));
      const auto stateKey = data.contains("state_settings") ? "state_settings" : "state";
      if (data.contains(stateKey))
        merge(merged, tomlText(data[stateKey].value("content", "")));
    } else if (data.contains("merged_config"))
      merged = tomlText(data["merged_config"].value("content", ""));
    else if (data.contains("dark") || data.contains("light")) {
      auto palette =
          importNoctaliaPalette(config, {{"kind", "custom"}, {"identity", config.stem().string()}});
      saveImported(palette, config.stem().string(), themeIdentity(palette["theme"]["original"].dump()));
      report["imported"] = 1;
      return report;
    } else
      merged = data;
    config = config.parent_path();
    if (opts.state.empty())
      state = fs::weakly_canonical(config) == fs::weakly_canonical(noctaliaConfigDirectory())
                  ? noctaliaStateDirectory()
                  : config / "state";
    if (fs::is_directory(config / "config"))
      config /= "config";
  } else {
    if (opts.source.empty()) {
      std::string dirs = std::getenv("XDG_CONFIG_DIRS") ? std::getenv("XDG_CONFIG_DIRS") : "/etc/xdg";
      std::vector<fs::path> system;
      std::stringstream input(dirs);
      std::string part;
      while (std::getline(input, part, ':'))
        if (fs::path(part).is_absolute())
          system.push_back(fs::path(part) / "noctalia");
      for (auto it = system.rbegin(); it != system.rend(); ++it)
        if (fs::weakly_canonical(*it) != fs::weakly_canonical(config))
          merge(merged, reader.directory(*it));
    }
    merge(merged, reader.directory(config));
    if (fs::exists(state / "settings.toml"))
      merge(merged, reader.file(state / "settings.toml"));
  }
  for (auto issue : reader.issues)
    report["issues"].push_back(issue);
  const auto theme = merged.value("theme", Json::object());
  auto favorites = merged.value("wallpaper", Json::object()).value("favorite", Json::array());
  if (!favorites.is_array())
    throw std::runtime_error("Invalid Noctalia favourites");
  // Include locally available palette assets, even those not assigned to a wallpaper.
  for (const auto &[directory, kind] : std::vector<std::pair<fs::path, std::string>>{
           {config / "palettes", "custom"}, {state / "community-palettes", "community"}})
    if (fs::is_directory(directory))
      for (const auto &entry : fs::directory_iterator(directory))
        if (entry.is_regular_file() && entry.path().extension() == ".json") {
          check(alive);
          try {
            const auto name = kind == "community" ? decodedName(entry.path().stem().string())
                                                  : entry.path().stem().string();
            auto p = importNoctaliaPalette(entry.path(), {{"kind", kind}, {"identity", name}});
            saveImported(p, name, themeIdentity(kind + name + p["theme"]["original"].dump()));
          } catch (const std::exception &e) {
            report["issues"].push_back(entry.path().string() + ": " + e.what());
          }
        }
  if (favorites.empty() && theme.contains("source")) {
    auto wallpaper = merged.value("wallpaper", Json::object()).value("last", Json());
    if (wallpaper.is_string())
      favorites.push_back({{"path", wallpaper},
                           {"palette_source", theme["source"]},
                           {"builtin_palette", theme.value("builtin", "")},
                           {"community_palette", theme.value("community_palette", "")},
                           {"custom_palette", theme.value("custom_palette", "")},
                           {"wallpaper_scheme", theme.value("wallpaper_scheme", "m3-tonal-spot")},
                           {"theme_mode", theme.value("mode", "dark")}});
  }
  for (const auto &favorite : favorites) {
    check(alive);
    const auto portable = favorite.value("path", "");
    if (portable.empty())
      continue;
    fs::path path = expand(portable);
    if (path.is_relative())
      path = config / path;
    const auto expandedPath = fs::absolute(path).lexically_normal();
    path = relocate(expandedPath, opts);
    const auto id = themeIdentity(path.string());
    Json row = {{"portable_path", portable},
                {"resolved_path", path.string()},
                {"favorite", true},
                {"missing_wallpaper", !fs::exists(path)},
                {"noctalia", safeFavorite(favorite)}};
    if (path != expandedPath)
      row["export_path"] = path.string();
    if (!fs::exists(path))
      report["issues"].push_back("Wallpaper unavailable; association retained: " + path.string());
    editLibraryAnnotation(path, {{"favorite", true}});
    const auto kind = favorite.value("palette_source", "");
    try {
      if (!kind.empty()) {
        const std::string key = kind == "builtin"     ? "builtin_palette"
                                : kind == "community" ? "community_palette"
                                : kind == "custom"    ? "custom_palette"
                                                      : "wallpaper_scheme";
        const auto name =
            favorite.value(key, kind == "wallpaper" ? theme.value("wallpaper_scheme", "m3-tonal-spot") : "");
        Json p;
        if (kind == "builtin")
          p = builtinTheme(name);
        else if (kind == "wallpaper")
          p = generatePalette(path, name, alive);
        else if (kind == "custom" || kind == "community") {
          if (name.empty() || (kind == "custom" && fs::path(name).filename() != name))
            throw std::runtime_error("Invalid palette asset name");
          auto asset = (kind == "custom" ? config / "palettes" : state / "community-palettes") /
                       ((kind == "community" ? encoded(name) : name) + ".json");
          if (!fs::exists(asset))
            throw std::runtime_error("Unavailable palette asset: " + asset.string());
          p = importNoctaliaPalette(asset, {{"kind", kind}, {"identity", name}});
        } else
          throw std::runtime_error("Unknown palette source: " + kind);
        applyNoctaliaParameters(
            p,
            {{"pure_black_dark", theme.value("pure_black_dark", false)},
             {"terminal_colors", theme.value("terminal_colors", "palette")},
             {"high_contrast", merged.value("accessibility", Json::object()).value("high_contrast", false)}});
        p["wallpaper"] = path.string();
        p["theme"]["extensions"]["noctalia"]["favorite"] = safeFavorite(favorite);
        setThemePolicy(p, favorite.value("theme_mode", theme.value("mode", "dark")));
        const auto origin = themeIdentity(kind + name + p["theme"]["original"].dump());
        row["palette_name"] = saveImported(p, name, origin);
        if (auto existing = loadWallpaperPalette(path)) {
          if (existing->at("theme")["original"] != p["theme"]["original"])
            report["issues"].push_back("Existing wallpaper association retained: " + path.string());
        } else
          saveWallpaperPalette(path, p);
      }
    } catch (const std::exception &e) {
      check(alive);
      row["unresolved"] = e.what();
      report["issues"].push_back(path.string() + ": " + e.what());
    }
    if (stored["associations"].contains(id) && stored["associations"][id] == row)
      report["repeated"] = report["repeated"].get<int>() + 1;
    else {
      stored["associations"][id] = row;
      report["imported"] = report["imported"].get<int>() + 1;
    }
    report["associations"].push_back(row);
  }
  writeState(registryPath(), stored);
  return report;
}
Json exportNoctaliaThemes(const fs::path &destination, const std::atomic_bool *alive) {
  fs::create_directories(destination);
  SessionLock lock((destination / ".ballpaper-export.lock").string());
  if (!lock.acquired())
    throw std::runtime_error("Another theme export is running");
  auto stored = registry();
  Json report = {{"issues", Json::array()},
                 {"palettes", 0},
                 {"favorites", 0},
                 {"directory", fs::absolute(destination).string()}};
  // Include Ballpaper's own associations and plain favourites, not only prior imports.
  const auto annotations = loadLibraryAnnotations();
  for (const auto &[path, annotation] : annotations["items"].items())
    if (annotation.value("favorite", false)) {
      const auto id = themeIdentity(path);
      if (!stored["associations"].contains(id))
        stored["associations"][id] = {{"resolved_path", path}, {"portable_path", path}, {"favorite", true}};
    }
  const auto profiles = configDirectory() / "wallpaper-palettes";
  if (fs::is_directory(profiles))
    for (const auto &file : fs::directory_iterator(profiles))
      if (file.path().extension() == ".toml") {
        auto data = readSettings(file.path());
        const std::string path = data.at("wallpaper");
        const auto id = themeIdentity(path);
        if (!stored["associations"].contains(id))
          stored["associations"][id] = {
              {"resolved_path", path}, {"portable_path", path}, {"favorite", false}};
      }
  ConfigReader reader;
  auto existing = reader.directory(destination / "config");
  if (fs::exists(destination / "state/settings.toml"))
    merge(existing, reader.file(destination / "state/settings.toml"));
  auto favorites = existing.value("wallpaper", Json::object()).value("favorite", Json::array());
  Json bundle = {{"version", 1}, {"associations", Json::object()}};
  for (auto &[id, row] : stored["associations"].items()) {
    check(alive);
    const std::string path = row.at("resolved_path");
    Json entry = {{"path", row.value("export_path", row.value("portable_path", path))}};
    auto p = loadWallpaperPalette(path);
    if (!p && row.contains("palette_name"))
      try {
        p = loadNamedPalette(row["palette_name"]);
      } catch (...) {
      }
    if (p) {
      *p = upgradeTheme(*p);
      row["theme"] = *p;
      const auto &source = (*p)["theme"]["source"];
      const std::string kind = source.value("kind", "custom"), identity = source.value("identity", "");
      const bool edited = themeEdited(*p);
      const auto parameters = (*p)["theme"]["recipe"].value("parameters", Json::object());
      const bool transformed = parameters.value("pure_black_dark", false) ||
                               parameters.value("high_contrast", false) ||
                               parameters.value("terminal_colors", "") == "standard";
      if (!edited && !transformed && kind == "builtin") {
        entry["palette_source"] = "builtin";
        entry["builtin_palette"] = identity;
      } else if (!edited && !transformed && (kind == "custom" || kind == "community") && !identity.empty() &&
                 (kind == "community" || fs::path(identity).filename() == identity)) {
        auto asset = destination / (kind == "custom" ? "config/palettes" : "state/community-palettes") /
                     ((kind == "community" ? encoded(identity) : identity) + ".json");
        auto data = exportNoctaliaPalette(*p);
        if (fs::exists(asset) && Json::parse(std::ifstream(asset)) != data) {
          report["issues"].push_back("Palette name collision exported as a custom copy: " + identity);
          const auto name = "ballpaper-" + themeIdentity(data.dump());
          asset = destination / "config/palettes" / (name + ".json");
          entry["palette_source"] = "custom";
          entry["custom_palette"] = name;
        } else {
          entry["palette_source"] = kind;
          entry[kind + "_palette"] = identity;
        }
        if (fs::exists(asset) && Json::parse(std::ifstream(asset)) != data)
          throw std::runtime_error("Palette destination collision: " + asset.string());
        writeState(asset, data);
        report["palettes"] = report["palettes"].get<int>() + 1;
      } else if (!edited && !transformed && kind == "wallpaper-generated" && fs::exists(path) &&
                 (*p)["theme"]["recipe"].value("backend", "") == "noctalia-core") {
        entry["palette_source"] = "wallpaper";
        entry["wallpaper_scheme"] = (*p)["theme"]["recipe"]["scheme"];
      } else {
        const auto name = "ballpaper-" + themeIdentity((*p)["colors"].dump());
        auto data = exportNoctaliaPalette(*p);
        auto target = destination / "config/palettes" / (name + ".json");
        if (fs::exists(target) && Json::parse(std::ifstream(target)) != data)
          throw std::runtime_error("Palette destination collision: " + target.string());
        writeState(target, data);
        entry["palette_source"] = "custom";
        entry["custom_palette"] = name;
        report["palettes"] = report["palettes"].get<int>() + 1;
        if (edited)
          report["issues"].push_back("Noctalia applies 15 fixed shell roles and terminal colours; derived "
                                     "role overrides remain exact in the portable bundle: " +
                                     name);
      }
      entry["theme_mode"] = (*p)["theme"]["mode_policy"];
    } else if (row.contains("noctalia")) {
      entry = row["noctalia"];
      entry["path"] = row.value("export_path", row.value("portable_path", path));
      if (row.contains("unresolved"))
        report["issues"].push_back(row["unresolved"]);
    }
    bool collision = false;
    for (const auto &old : favorites)
      if (old.value("path", "") == entry["path"].get<std::string>()) {
        collision = true;
        if (old != entry)
          report["issues"].push_back("Kept destination favourite: " + entry["path"].get<std::string>());
        break;
      }
    if (!collision && (row.value("favorite", false) || p))
      favorites.push_back(entry);
    bundle["associations"][id] = row;
  }
  // Also include all named palettes in the portable bundle for independent reuse.
  bundle["named"] = Json::object();
  for (const auto &name : listNamedPalettes()) {
    check(alive);
    auto palette = loadNamedPalette(name);
    bundle["named"][name.get<std::string>()] = palette;
    auto data = exportNoctaliaPalette(palette);
    data["name"] = name;
    auto path = destination / "config/palettes" / ("ballpaper-" + themeIdentity(data.dump()) + ".json");
    if (fs::exists(path) && Json::parse(std::ifstream(path)) != data)
      throw std::runtime_error("Palette destination collision: " + path.string());
    writeState(path, data);
    report["palettes"] = report["palettes"].get<int>() + 1;
  }
  // Export only theme associations. Never duplicate unrelated installation settings or secrets.
  auto fragment = readSettings(destination / "config/ballpaper.toml");
  fragment["wallpaper"]["favorite"] = favorites;
  writeSettings(destination / "config/ballpaper.toml", fragment);
  // State has final precedence; merge only favourites if that file already exists.
  if (fs::exists(destination / "state/settings.toml")) {
    auto state = readSettings(destination / "state/settings.toml");
    state["wallpaper"]["favorite"] = favorites;
    writeSettings(destination / "state/settings.toml", state);
  }
  writeState(destination / "ballpaper-themes.json", bundle);
  report["favorites"] = favorites.size();
  if (report["palettes"].get<int>() > 0)
    report["issues"].push_back("Noctalia custom palettes derive shell roles from 15 fixed inputs; the "
                               "portable bundle preserves every resolved role exactly.");
  return report;
}
Json relocateThemeAssociations(const fs::path &from, const fs::path &to) {
  if (!from.is_absolute() || !to.is_absolute())
    throw std::runtime_error("Relocation requires absolute folder paths");
  fs::create_directories(configDirectory());
  SessionLock lock((configDirectory() / "theme-import.lock").string());
  if (!lock.acquired())
    throw std::runtime_error("Another theme import is running");
  auto data = registry();
  ThemeImportOptions opts;
  opts.relocate = {{from, to}};
  Json moved = Json::array();
  struct Move {
    std::string id;
    fs::path old, path;
    Json row;
  };
  std::vector<Move> pending;
  std::set<fs::path> destinations;
  for (const auto &[id, row] : data["associations"].items()) {
    const fs::path old = row.at("resolved_path").get<std::string>();
    const auto path = relocate(old, opts);
    if (path == old)
      continue;
    if (!destinations.insert(path).second || data["associations"].contains(themeIdentity(path.string())) ||
        loadWallpaperPalette(path))
      throw std::runtime_error("Destination already has an association: " + path.string());
    pending.push_back({id, old, path, row});
  }
  // Write replacement profiles before publishing the registry. Keep originals until publication succeeds.
  for (auto &move : pending) {
    auto &next = move.row;
    next["resolved_path"] = move.path.string();
    next["export_path"] = move.path.string();
    next["missing_wallpaper"] = !fs::exists(move.path);
    if (auto p = loadWallpaperPalette(move.old))
      saveWallpaperPalette(move.path, *p);
    data["associations"].erase(move.id);
    data["associations"][themeIdentity(move.path.string())] = next;
    moved.push_back(next);
  }
  writeState(registryPath(), data);
  for (const auto &move : pending) {
    fs::remove(configDirectory() / "wallpaper-palettes" /
               (themeIdentity(fs::weakly_canonical(fs::absolute(move.old)).string()) + ".toml"));
    if (move.row.value("favorite", false)) {
      editLibraryAnnotation(move.path, {{"favorite", true}});
      editLibraryAnnotation(move.old, {{"favorite", false}});
    }
  }
  return moved;
}
} // namespace ballpaper
