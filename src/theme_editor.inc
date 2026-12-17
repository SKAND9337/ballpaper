// Included in Picker: all edits stay in the draft until explicitly saved/applied.
void rememberTheme(bool gesture = false) {
  if (!gesture || !themeGesture)
    themeHistory.remember(palette);
  if (gesture)
    themeGesture = true;
  paletteDraft = true;
}
std::string themeHex(const std::string &role, const std::string &variant) const {
  if (!palette.contains("colors") || !palette["colors"].contains(role))
    return "#808080";
  return palette["colors"][role][variant]["color"].get<std::string>();
}
Color themeColour(const std::string &role, const std::string &variant) const {
  auto value = themeHex(role, variant);
  auto c = rgbHex(std::stoul(value.substr(1, 6), nullptr, 16));
  if (value.size() == 9)
    c.a = std::stoul(value.substr(7, 2), nullptr, 16) / 255.F;
  return c;
}
void selectThemeRole(std::string role, std::string variant, std::vector<std::string> choices = {}) {
  selectedThemeRole = std::move(role);
  colorMode = std::move(variant);
  componentRoles = std::move(choices);
  editingRole.clear();
  if (window.width() - 246 < 820) {
    themeCompactInspector = true;
    pageScroll = 0;
  }
  if (componentRoles.size() > 1)
    contrastRole = componentRoles[1];
  status = "Selected " + selectedThemeRole + " · " + colorMode + ". Preview only until saved.";
  invalidate();
}
std::string themeRoleLabel(std::string role) const {
  static const std::map<std::string, std::string> names{{"primary", "Accent"},
                                                        {"on_primary", "Text on accent"},
                                                        {"primary_container", "Active title bar"},
                                                        {"on_primary_container", "Active title text"},
                                                        {"surface", "Window background"},
                                                        {"on_surface", "Desktop text"},
                                                        {"surface_container", "Panel background"},
                                                        {"surface_container_low", "Inactive title bar"},
                                                        {"surface_container_high", "Notification background"},
                                                        {"on_surface_variant", "Secondary text"},
                                                        {"outline", "Window border"},
                                                        {"outline_variant", "Inactive border"},
                                                        {"secondary_container", "Widget background"},
                                                        {"on_secondary_container", "Widget text"},
                                                        {"error_container", "Error background"},
                                                        {"on_error_container", "Error text"},
                                                        {"terminal_selection_bg", "Terminal selection"},
                                                        {"terminal_selection_fg", "Selected terminal text"}};
  if (auto it = names.find(role); it != names.end())
    return it->second;
  std::replace(role.begin(), role.end(), '_', ' ');
  if (!role.empty())
    role[0] = std::toupper(role[0]);
  return role;
}
std::string schemeLabel(const std::string &id) const {
  static const std::map<std::string, std::string> names{{"m3-tonal-spot", "Balanced"},
                                                        {"m3-content", "Image colours"},
                                                        {"m3-fruit-salad", "Playful colours"},
                                                        {"m3-rainbow", "Rainbow accents"},
                                                        {"m3-monochrome", "Greyscale"},
                                                        {"vibrant", "Vivid accents"},
                                                        {"faithful", "True to wallpaper"},
                                                        {"soft", "Soft colours"},
                                                        {"dysfunctional", "Bold contrasts"},
                                                        {"muted", "Muted colours"},
                                                        {"comfort", "Hellwal · Comfort"},
                                                        {"classic", "Hellwal · Classic"},
                                                        {"neon", "Hellwal · Neon"},
                                                        {"monochrome", "Hellwal · Monochrome"}};
  auto it = names.find(id);
  return it == names.end() ? id : it->second;
}
std::string themeSourceLabel(const Json &p) const {
  const auto source = p.value("theme", Json::object()).value("source", Json::object());
  const auto kind = source.value("kind", "custom");
  if (kind == "wallpaper-generated")
    return "From wallpaper";
  if (kind == "builtin")
    return "Built-in theme";
  if (kind == "community")
    return "Community theme";
  return "Custom theme";
}
void themeSourceSummary(float x, float y, float width) {
  if (palette.empty())
    return;
  const auto &model = palette["theme"];
  const auto &source = model["source"];
  const auto recipe = model.value("recipe", Json::object());
  const bool image = source.value("kind", "") == "wallpaper-generated";
  const std::string origin = source.value("wallpaper", "");
  const auto title = image ? schemeLabel(recipe.value("scheme", ""))
                           : source.value("name", source.value("identity", "Custom colours"));
  const bool edited = themeEdited(palette);
  rect(*root, x, y, width, 68, rgbHex(appColours.palette.elevated), 9);
  rect(*root, x + 12, y + 12, 4, 44, themeColour("primary", colorMode), 2);
  text(*root, x + 28, y + 9, themeSourceLabel(palette) + " · " + title + (edited ? " · Edited" : ""), 15, ink,
       width - 42);
  std::string detail = image ? (origin.empty() ? "Original image not recorded · "
                                               : fs::path(origin).filename().string() + " · ") +
                                   recipe.value("backend", "Unknown generator")
                             : "Colours supplied by this theme; the wallpaper is a preview backdrop.";
  text(*root, x + 28, y + 33, detail, 11, muted, width - 42);
  const auto association = palette.value("wallpaper", "");
  text(*root, x + 28, y + 49,
       association.empty() ? "No wallpaper association" : "Linked wallpaper: " + association, 10, muted,
       width - 42);
}
void desktopThemePreview(float x, float y, float width, float height) {
  rect(*root, x, y, width, height, rgbHex(0x263040), 12);
  auto wallpaper = !filtered.empty() ? items[filtered[selected]].path : palette.value("wallpaper", "");
  if (!wallpaper.empty())
    thumbnail(wallpaper, x, y, width, height, 12, 768);
  const float divider = width * themeDivider;
  const auto firstHit = hits.size();
  // Layout in a fixed desktop coordinate space, then scale to the preview's available size.
  const float sx = width / 640.F, sy = height / 440.F, scale = std::min(sx, sy);
  for (const std::string variant : {"dark", "light"}) {
    const float start = variant == "dark" ? 0 : divider, finish = variant == "dark" ? divider : width;
    auto clip = std::make_unique<RectNode>();
    clip->setPosition(x + start, y);
    clip->setSize(finish - start, height);
    clip->setStyle({.fillMode = FillMode::None});
    clip->setClipChildren(true);
    auto body = std::make_unique<Node>();
    body->setPosition(-start, 0);
    auto &node = *body;
    clip->addChild(std::move(body));
    contentParent().addChild(std::move(clip));
    auto box = [&](float a, float b, float w, float h, const std::string &role, float radius = 6) {
      rect(node, a * sx, b * sy, w * sx, h * sy, themeColour(role, variant), radius * scale);
    };
    auto label = [&](float a, float b, std::string value, const std::string &role, float size = 12,
                     float max = 200) {
      if (scale < .5F && size < 14)
        return; // Small desktop thumbnails use shapes instead of overlapping tiny labels.
      text(node, a * sx, b * sy, value, std::max(5.F, size * scale), themeColour(role, variant), max * sx);
    };
    auto selectable = [&](float a, float b, float w, float h, std::vector<std::string> roles) {
      const float l = std::max(start, a * sx), r = std::min(finish, (a + w) * sx);
      if (r > l)
        hit(x + l, y + b * sy, r - l, h * sy,
            [this, roles, variant] { selectThemeRole(roles.front(), variant, roles); });
    };
    box(10, 10, 620, 30, "surface_container", 10);
    label(23, 18, "●   Workspaces    1  2  3", "on_surface", 11, 300);
    label(495, 18, "12:34   Wi-Fi   84%", "primary", 10, 128);
    selectable(10, 10, 620, 30, {"on_surface", "surface_container", "primary"});
    // Inactive window behind the active application.
    box(39, 79, 365, 242, "outline_variant", 9);
    box(41, 81, 361, 238, "surface_container_low", 7);
    label(55, 89, "Files       Documents", "on_surface_variant", 11, 300);
    selectable(39, 79, 365, 242, {"on_surface_variant", "surface_container_low", "outline_variant"});
    // Active application, with a real sidebar, content and actions.
    box(66, 119, 392, 226, "outline", 9);
    box(68, 121, 388, 222, "surface", 7);
    selectable(66, 119, 392, 226, {"on_surface", "surface", "outline"});
    box(68, 121, 388, 28, "primary_container", 5);
    label(81, 129, "Settings                                 −  □  ×", "on_primary_container", 11, 367);
    selectable(68, 121, 388, 28, {"on_primary_container", "primary_container", "outline"});
    box(69, 151, 103, 190, "surface_container_low", 0);
    label(82, 168, "Workspace", "on_surface_variant", 11, 88);
    box(78, 193, 86, 25, "secondary_container", 5);
    label(87, 200, "Appearance", "on_secondary_container", 10, 80);
    selectable(78, 193, 86, 25, {"secondary_container", "on_secondary_container"});
    label(82, 235, "Notifications", "on_surface_variant", 10, 85);
    label(82, 266, "Shortcuts", "on_surface_variant", 10, 85);
    label(188, 168, "Make it yours", "on_surface", 18, 248);
    label(188, 197, "A workspace that feels like home.", "on_surface_variant", 11, 250);
    box(188, 223, 116, 29, "primary", 6);
    label(209, 231, "Continue", "on_primary", 11, 100);
    selectable(188, 223, 116, 29, {"primary", "on_primary"});
    box(188, 267, 250, 34, "error_container", 5);
    label(199, 278, "!  Could not connect", "on_error_container", 11, 225);
    selectable(188, 267, 250, 34, {"on_error_container", "error_container", "error"});
    // Floating widget and notification leave visible wallpaper between windows.
    box(488, 59, 135, 83, "secondary_container", 10);
    label(501, 71, "Friday, 12 December", "on_secondary_container", 10, 112);
    label(502, 99, "18°  Clear", "on_secondary_container", 20, 114);
    selectable(488, 59, 135, 83, {"secondary_container", "on_secondary_container"});
    box(421, 158, 202, 58, "surface_container_high", 9);
    label(434, 169, "●  Theme saved", "on_surface", 12, 175);
    label(434, 191, "Ready for your desktop", "on_surface_variant", 10, 175);
    selectable(421, 158, 202, 58, {"on_surface", "surface_container_high", "on_surface_variant"});
    // Terminal overlaps the active window, as it would on a desktop.
    box(319, 241, 302, 155, "outline", 8);
    box(321, 243, 298, 151, "terminal_background", 7);
    selectable(319, 241, 302, 155, {"terminal_foreground", "terminal_background", "outline"});
    label(334, 252, "Terminal  ~", "terminal_foreground", 11, 270);
    box(333, 277, 125, 17, "terminal_selection_bg", 2);
    label(337, 279, "selected text", "terminal_selection_fg", 10, 115);
    selectable(333, 277, 125, 17, {"terminal_selection_fg", "terminal_selection_bg"});
    label(333, 304, "$ ballpaper", "terminal_foreground", 11, 140);
    box(429, 303, 8, 15, "terminal_cursor", 0);
    label(429, 304, "_", "terminal_cursor_text", 10, 8);
    selectable(425, 300, 20, 23, {"terminal_cursor", "terminal_cursor_text"});
    const char *names[] = {"black", "red", "green", "yellow", "blue", "magenta", "cyan", "white"};
    for (int i = 0; i < 16; ++i) {
      const std::string role = std::string("terminal_") + (i < 8 ? "normal_" : "bright_") + names[i % 8];
      const float a = 333 + (i % 8) * 34, b = 337 + (i / 8) * 23;
      box(a, b, 30, 18, role, 3);
      selectable(a, b, 30, 18, {role, "terminal_background"});
    }
    box(223, 407, 194, 26, "surface_container", 10);
    for (int i = 0; i < 5; ++i)
      box(238 + i * 35, 413, 18, 14, i % 2 ? "tertiary" : "primary", 4);
    selectable(223, 407, 194, 26, {"primary", "surface_container", "tertiary"});
  }
  // Match paint order: foreground components receive clicks before windows behind them.
  std::reverse(hits.begin() + firstHit, hits.end());
  rect(*root, x + divider - 1, y, 2, height, rgbHex(0xffffff));
  rect(*root, x + divider - 12, y + height / 2 - 19, 24, 38, rgbHex(0x20252c), 8);
  text(*root, x + divider - 8, y + height / 2 - 10, "↔", 14, rgbHex(0xffffff), 20);
  const auto before = hits.size();
  hit(x + divider - 12, y, 24, height, [this, x, width] {
    sliderDrag = [this, x, width](float value) {
      themeDivider = std::clamp((value - x) / width, 0.F, 1.F);
      invalidate();
    };
    sliderDrag(px);
  });
  if (hits.size() > before)
    std::rotate(hits.begin() + firstHit, hits.begin() + before, hits.end());
}
void renderThemeInspector(float x, float y, float width) {
  if (!palette["colors"].contains(selectedThemeRole))
    selectedThemeRole = palette["colors"].begin().key();
  std::vector<std::string> roles, labels;
  for (const auto &[role, value] : palette["colors"].items()) {
    roles.push_back(role);
    labels.push_back(themeRoleLabel(role));
  }
  auto index = [&](const std::string &role) {
    auto it = std::ranges::find(roles, role);
    return it == roles.end() ? 0 : int(it - roles.begin());
  };
  const bool roomy = width >= 450;
  dropdownButton(x, y, roomy ? (width - 8) / 2 : width, labels, index(selectedThemeRole),
                 [this, roles](int i) { selectThemeRole(roles[i], colorMode); });
  if (componentRoles.size() > 1) {
    std::vector<std::string> names;
    for (const auto &role : componentRoles)
      names.push_back(themeRoleLabel(role));
    dropdownButton(roomy ? x + (width + 8) / 2 : x, roomy ? y : y + 44, roomy ? (width - 8) / 2 : width,
                   names,
                   std::min(int(names.size() - 1), int(std::ranges::find(componentRoles, selectedThemeRole) -
                                                       componentRoles.begin())),
                   [this](int i) {
                     selectedThemeRole = componentRoles[i];
                     editingRole.clear();
                     invalidate();
                   });
  } else if (!roomy)
    text(*root, x, y + 54, "Click a desktop element to inspect its colours", 11, muted, width);
  if (roomy)
    y -= 44;
  const auto value = themeHex(selectedThemeRole, colorMode);
  rect(*root, x, y + 90, 30, 30, themeColour(selectedThemeRole, colorMode), 5);
  fieldButton(
      x + 38, y + 90, width - 142, editingRole.empty() ? value : hexDraft + "│",
      [this] {
        editingRole = selectedThemeRole;
        hexDraft = themeHex(selectedThemeRole, colorMode);
        replaceHex = true;
        invalidate();
      },
      !editingRole.empty(), 30);
  button(
      x + width - 96, y + 90, 96, themePickerOpen ? "Close picker" : "Pick colour",
      [this] {
        themePickerOpen = !themePickerOpen;
        invalidate();
      },
      false, 30);
  const auto original = palette["theme"]["original"]
                            .value(selectedThemeRole, Json::object())
                            .value(colorMode, Json::object())
                            .value("color", value);
  const bool manual =
      palette["theme"]["overrides"].value(colorMode, Json::object()).contains(selectedThemeRole);
  text(*root, x, y + 127,
       (manual              ? "Manual override"
        : value != original ? "Adjusted colour"
                            : "Original colour") +
           std::string(" · ") + original,
       11, muted, width);
  text(*root, x, y + 145, selectedThemeRole, 10, muted, width);
  float cy = y + 168;
  if (themePickerOpen) {
    auto hsv = hsvFromHex(value.substr(0, 7));
    const float ch = 80;
    for (int a = 0; a < 24; ++a)
      for (int b = 0; b < 10; ++b)
        rect(*root, x + a * width / 24, cy + b * ch / 10, width / 24 + 1, ch / 10 + 1,
             rgbHex(std::stoul(hsvToHex({hsv.hue, a / 23.F, 1 - b / 9.F}).substr(1), nullptr, 16)));
    rect(*root, x + hsv.saturation * (width - 6), cy + (1 - hsv.value) * (ch - 6), 6, 6, rgbHex(0xffffff), 3);
    const float planeTop = cy - (scrollContent ? pageScroll : 0);
    hit(x, cy, width, ch, [this, x, width, planeTop, ch, hsv] {
      sliderDrag = [this, x, width, planeTop, ch, hsv](float pointer) {
        rememberTheme(true);
        auto c = hsv;
        c.saturation = std::clamp((pointer - x) / width, 0.F, 1.F);
        c.value = 1 - std::clamp((py - planeTop) / ch, 0.F, 1.F);
        setPaletteRole(palette, selectedThemeRole, colorMode,
                       hsvToHex(c) + themeHex(selectedThemeRole, colorMode).substr(7));
        invalidate();
      };
      sliderDrag(px);
    });
    slider(x, cy + 85, width, hsv.hue * 360, 0, 359, 1, [this](float value) {
      rememberTheme(true);
      auto c = hsvFromHex(themeHex(selectedThemeRole, colorMode).substr(0, 7));
      c.hue = value / 360;
      setPaletteRole(palette, selectedThemeRole, colorMode,
                     hsvToHex(c) + themeHex(selectedThemeRole, colorMode).substr(7));
    });
    cy += 123;
  }
  text(*root, x, cy, "Adjust", 12, ink, 50);
  const std::vector<std::string> scopes{"This role", "Group", "All colours"};
  for (int i = 0; i < 3; ++i) {
    auto id = i == 0 ? "role" : i == 1 ? "group" : "all";
    button(
        x + 50 + i * (width - 50) / 3, cy - 5, (width - 56) / 3, scopes[i],
        [this, id] {
          themeScope = id;
          invalidate();
        },
        themeScope == id, 26);
  }
  const std::string scope = themeScope == "all"     ? "all"
                            : themeScope == "group" ? "group:" + themeRoleGroup(selectedThemeRole)
                                                    : "role:" + selectedThemeRole;
  const auto values =
      palette["theme"]["adjustments"].value(colorMode, Json::object()).value(scope, Json::object());
  const std::array<std::string, 4> fields{"hue", "saturation", "brightness", "contrast"};
  const float cell = (width - 18) / 2;
  for (int i = 0; i < 4; ++i) {
    const auto field = fields[i];
    const auto v = values.value(field, field == "hue" ? 0.F : 100.F);
    const float a = x + (i % 2) * (cell + 18), b = cy + 32 + (i / 2) * 51;
    auto title = field;
    title[0] = std::toupper(title[0]);
    text(*root, a, b, title + " " + std::to_string(int(v)) + (field == "hue" ? "°" : "%"), 11, ink, cell);
    slider(
        a, b + 15, cell, v, field == "hue" ? -180 : 0, field == "hue" ? 180 : 200, 1,
        [this, field, scope](float v) {
          rememberTheme(true);
          auto settings =
              palette["theme"]["adjustments"].value(colorMode, Json::object()).value(scope, Json::object());
          settings[field] = v;
          setThemeAdjustment(palette, colorMode, scope, settings);
        });
  }
  button(
      x, cy + 139, cell, "Reset role",
      [this] {
        rememberTheme();
        resetThemeRole(palette, colorMode, selectedThemeRole);
        invalidate();
      },
      false, 28);
  button(
      x + cell + 18, cy + 139, cell, "Reset adjustment",
      [this, scope] {
        rememberTheme();
        resetThemeAdjustments(palette, colorMode, scope);
        invalidate();
      },
      false, 28);
  text(*root, x, cy + 175,
       manual ? "Reset this override to let adjustments affect it."
              : "Adjustments: " + (themeScope == "group" ? themeRoleGroup(selectedThemeRole)
                                   : themeScope == "all" ? "all colours"
                                                         : themeRoleLabel(selectedThemeRole)),
       10, muted, width);
  if (!palette["colors"].contains(contrastRole))
    contrastRole = "surface";
  const auto ratio =
      colourContrast(themeHex(selectedThemeRole, colorMode), themeHex(contrastRole, colorMode));
  char reading[80];
  std::snprintf(reading, sizeof(reading), "Contrast %.2f : 1 · %s", ratio,
                ratio >= 4.5 ? "AA text passes" : "Below AA text");
  text(*root, x, cy + 202, reading, 12, ink, width);
  dropdownButton(x, cy + 224, width, labels, index(contrastRole), [this, roles](int i) {
    contrastRole = roles[i];
    invalidate();
  });
  button(
      x, cy + 270, width, "Improve readability to 4.5 : 1",
      [this] {
        rememberTheme();
        improveThemeContrast(palette, colorMode, selectedThemeRole, contrastRole);
        invalidate();
      },
      false, 30);
}
void importThemeUI(ThemeImportOptions options) {
  work([this, options] {
    auto report = importNoctaliaThemes(options, &alive);
    writeState(configDirectory() / "theme-import-report.json", report);
    DeferredCall::callLater([this, report] {
      if (alive) {
        themeImportReport = report;
        namedPalettes = listNamedPalettes().get<std::vector<std::string>>();
        invalidate();
      }
    });
    return "Import: " + std::to_string(report["imported"].get<int>()) + " new/updated; " +
           std::to_string(report["repeated"].get<int>()) + " already imported; " +
           std::to_string(report["issues"].size()) + " issues. Details: theme-import-report.json";
  });
}
void prepareThemeCatalog() {
  const auto wallpaper = filtered.empty() ? std::string() : items[filtered[selected]].path;
  const auto key = themeSourceCategory + "|" + wallpaper + "|" + Json(namedPalettes).dump();
  if (themeCatalogKey == key)
    return;
  themeCatalogKey = key;
  themeCatalog.clear();
  themeCatalogErrors.clear();
  if (themeCatalogJob)
    *themeCatalogJob = false;
  auto token = themeCatalogJob = std::make_shared<std::atomic_bool>(true);
  const auto category = themeSourceCategory;
  const auto names = category == "builtin" ? builtinThemeNames()
                     : category == "saved" ? namedPalettes
                                           : generationSchemes();
  const auto item = filtered.empty() ? Item{} : items[filtered[selected]];
  launch([this, key, token, category, names, wallpaper, item] {
    fs::path image = wallpaper;
    std::string sourceError;
    if (category == "wallpaper")
      try {
        image = downloadOnlineItem(item, token.get());
      } catch (const std::exception &e) {
        sourceError = e.what();
      }
    for (const auto &name : names) {
      if (!alive || !*token)
        return;
      try {
        if (!sourceError.empty())
          throw std::runtime_error(sourceError);
        auto result = category == "builtin" ? builtinTheme(name)
                      : category == "saved" ? loadNamedPalette(name)
                                            : generateNativePalette(image, name, token.get());
        if (!alive || !*token)
          return;
        DeferredCall::callLater([this, key, token, name, result = std::move(result)] {
          if (alive && *token && themeCatalogKey == key) {
            themeCatalog[name] = result;
            invalidate();
          }
        });
      } catch (const std::exception &e) {
        const std::string error = e.what();
        if (!alive || !*token)
          return;
        DeferredCall::callLater([this, key, token, error, name] {
          if (alive && *token && themeCatalogKey == key) {
            status = error;
            themeCatalogErrors[name] = error;
            invalidate();
          }
        });
      }
    }
    if (alive && *token)
      DeferredCall::callLater([this, key, token] {
        if (alive && *token && themeCatalogKey == key) {
          themeCatalogJob.reset();
          invalidate();
        }
      });
  });
}
void themeChoiceCard(float x, float y, float width, const std::string &name) {
  const bool wallpaper = themeSourceCategory == "wallpaper";
  auto it = themeCatalog.find(name);
  const bool ready = it != themeCatalog.end();
  const auto title = wallpaper ? schemeLabel(name) : name;
  rect(*root, x, y, width, 182, rgbHex(appColours.palette.elevated), 10);
  const float a = x + 8, b = y + 8, w = width - 16;
  auto c = [&](const std::string &role) {
    if (!ready)
      return rgbHex(appColours.palette.container);
    const auto value = it->second["colors"]
                           .value(role, Json::object())
                           .value(colorMode, Json::object())
                           .value("color", std::string("#808080"));
    return rgbHex(std::stoul(value.substr(1, 6), nullptr, 16));
  };
  rect(*root, a, b, w, 112, c("surface_dim"), 6);
  if (!filtered.empty())
    thumbnail(items[filtered[selected]].path, a, b, w, 112, 6, 256);
  rect(*root, a + 5, b + 5, w - 10, 13, c("surface_container"), 4);
  rect(*root, a + 12, b + 9, 28, 4, c("primary"), 2);
  rect(*root, a + w * .12F, b + 28, w * .62F, 65, c("outline"), 4);
  rect(*root, a + w * .12F + 1, b + 29, w * .62F - 2, 63, c("surface"), 3);
  rect(*root, a + w * .12F + 2, b + 30, w * .62F - 4, 10, c("primary_container"), 2);
  rect(*root, a + w * .19F, b + 50, w * .30F, 4, c("on_surface"), 1);
  rect(*root, a + w * .19F, b + 65, w * .22F, 13, c("primary"), 3);
  rect(*root, a + w * .51F, b + 61, w * .42F, 43, c("terminal_background"), 4);
  rect(*root, a + w * .55F, b + 68, w * .16F, 3, c("terminal_foreground"), 1);
  for (int i = 0; i < 4; ++i) {
    const char *roles[] = {"terminal_normal_red", "terminal_normal_green", "terminal_normal_blue",
                           "terminal_normal_yellow"};
    rect(*root, a + w * .55F + i * w * .08F, b + 85, w * .06F, 8, c(roles[i]), 2);
  }
  text(*root, x + 12, y + 129, title, 14, ink, width - 24);
  text(*root, x + 12, y + 153,
       ready ? (wallpaper ? name : themeSourceLabel(it->second))
             : (themeCatalogErrors.contains(name) ? "Preview unavailable" : "Preparing preview…"),
       10, muted, width - 24);
  hit(x, y, width, 182, [this, name, wallpaper] {
    auto found = themeCatalog.find(name);
    if (found == themeCatalog.end()) {
      status = themeCatalogErrors.contains(name) ? themeCatalogErrors.at(name)
                                                 : "Preview is still being prepared.";
      invalidate();
      return;
    }
    if (themeJob)
      *themeJob = false;
    themeJob.reset();
    ++themeJobId;
    rememberTheme();
    auto result = found->second;
    if (wallpaper) {
      scheme = name;
      if (!palette.empty() && palette.value("wallpaper", "") == result.value("wallpaper", ""))
        regenerateTheme(palette, std::move(result));
      else
        palette = std::move(result);
    } else
      palette = std::move(result);
    themeView = "Editor";
    themeCompactInspector = false;
    pageScroll = 0;
    editingRole.clear();
    componentRoles.clear();
    status = "Theme loaded into preview. Save when ready; Undo restores the previous theme.";
    invalidate();
  });
}
void renderThemeSources(float left, float area, float h) {
  const std::vector<std::string> names{"Wallpaper", "Built-in themes", "Saved themes"};
  const std::vector<std::string> ids{"wallpaper", "builtin", "saved"};
  for (int i = 0; i < 3; ++i)
    button(
        left + i * (area + 8) / 3, 178, (area - 16) / 3, names[i],
        [this, id = ids[i]] {
          themeSourceCategory = id;
          pageScroll = 0;
          invalidate();
        },
        themeSourceCategory == ids[i], 30);
  prepareThemeCatalog();
  const auto choices = themeSourceCategory == "builtin" ? builtinThemeNames()
                       : themeSourceCategory == "saved" ? namedPalettes
                                                        : generationSchemes();
  const int columns = area >= 1000 ? 4 : area >= 700 ? 3 : 2;
  const float cell = (area - (columns - 1) * 14) / columns;
  beginScroll(218, h - 112,
              280 + ((choices.size() + columns - 1) / columns) * 196 +
                  (themeSourceCategory == "wallpaper" ? 112 : 0));
  const std::string detail =
      themeSourceCategory == "wallpaper"
          ? "Colours sampled locally from " +
                (filtered.empty() ? std::string("your selected wallpaper") : items[filtered[selected]].name)
      : themeSourceCategory == "builtin" ? "Ready-made colour themes. Wallpaper shown only as a backdrop."
                                         : "Your saved and imported themes. Choose a desktop to edit it.";
  text(*root, left, 225, detail, 12, muted, area);
  if (choices.empty())
    text(*root, left, 270, "No saved themes yet. Use Import / save to import Noctalia themes or save one.", 14, ink, area);
  for (std::size_t i = 0; i < choices.size(); ++i) {
    const float y = 258 + (i / columns) * 196;
    if (y + 182 - pageScroll >= scrollTop && y - pageScroll <= scrollBottom)
      themeChoiceCard(left + (i % columns) * (cell + 14), y, cell, choices[i]);
  }
  if (themeSourceCategory == "wallpaper") {
    const float y = 270 + ((choices.size() + columns - 1) / columns) * 196;
    text(*root, left, y, "Optional Hellwal generator (requires Hellwal)", 12, muted, area);
    const std::vector<std::string> styles{"comfort", "classic", "neon", "monochrome"},
        labels{"Comfort", "Classic", "Neon", "Monochrome"};
    auto at = std::ranges::find(styles, scheme);
    dropdownButton(left, y + 25, area * .6F, labels, at == styles.end() ? 0 : int(at - styles.begin()),
                   [this, styles](int i) {
                     scheme = styles[i];
                     invalidate();
                   });
    button(left + area * .6F + 8, y + 25, area * .4F - 8, "Generate", [this, styles] {
      if (std::ranges::find(styles, scheme) == styles.end())
        scheme = "comfort";
      generateColors();
      themeView = "Editor";
      pageScroll = 0;
    });
  }
  endScroll();
}
void renderThemeEditor(float left, float area, float /*w*/, float h) {
  const std::vector<std::string> views{"Editor", "Generate", "Library"};
  const std::vector<std::string> labels{"Desktop", "Choose colours", "Import / save"};
  for (int i = 0; i < 3; ++i)
    button(
        left + i * (area + 8) / 3, 126, (area - 16) / 3, labels[i],
        [this, v = views[i]] {
          themeView = v;
          editingRole.clear();
          editingThemeName = false;
          themePathField.clear();
          pageScroll = 0;
          if (v == "Generate") {
            const auto kind =
                palette.value("theme", Json::object()).value("source", Json::object()).value("kind", "");
            themeSourceCategory = kind == "builtin"               ? "builtin"
                                  : kind == "wallpaper-generated" ? "wallpaper"
                                                                  : "saved";
            themeCatalogKey.clear();
          }
          invalidate();
        },
        themeView == views[i]);
  if (themeView == "Editor") {
    if (palette.empty()) {
      text(*root, left, 190,
           themeJob ? "Sampling colours from your wallpaper…"
                    : "Choose colours to start building your desktop theme.",
           15, ink, area);
    } else {
      const bool wide = area >= 820;
      if (!wide) {
        if (themeCompactInspector) {
          beginScroll(176, h - 112, 220 + 436 + (themePickerOpen ? 123 : 0));
          button(
              left, 178, 150, "← Desktop preview",
              [this] {
                themeCompactInspector = false;
                pageScroll = 0;
                invalidate();
              },
              false, 30);
          button(
              left + 158, 178, 100, colorMode == "dark" ? "Editing dark" : "Editing light",
              [this] {
                colorMode = colorMode == "dark" ? "light" : "dark";
                editingRole.clear();
                invalidate();
              },
              false, 30);
          button(
              left + 266, 178, 64, "Undo",
              [this] {
                if (themeHistory.undo(palette))
                  paletteDraft = true;
                invalidate();
              },
              false, 30);
          button(
              left + 338, 178, 64, "Redo",
              [this] {
                if (themeHistory.redo(palette))
                  paletteDraft = true;
                invalidate();
              },
              false, 30);
          renderThemeInspector(left, 220, area);
          endScroll();
        } else {
          const auto &source = palette["theme"]["source"];
          const bool image = source.value("kind", "") == "wallpaper-generated";
          text(*root, left, 180,
               themeSourceLabel(palette) + " · " +
                   (image ? schemeLabel(palette["theme"]["recipe"].value("scheme", ""))
                          : source.value("name", source.value("identity", "Custom"))),
               14, ink, area);
          text(*root, left, 202,
               image ? "Image: " + source.value("wallpaper", "Original image not recorded")
                     : "Theme colours · wallpaper shown as a backdrop",
               10, muted, area);
          button(
              left, 222, 88, "Edit dark",
              [this] {
                colorMode = "dark";
                invalidate();
              },
              colorMode == "dark", 28);
          button(
              left + 96, 222, 88, "Edit light",
              [this] {
                colorMode = "light";
                invalidate();
              },
              colorMode == "light", 28);
          button(
              left + 192, 222, area - 192, "Edit colours →",
              [this] {
                themeCompactInspector = true;
                pageScroll = 0;
                invalidate();
              },
              false, 28);
          text(*root, left, 257, "DARK", 10, muted, 50);
          text(*root, left + area / 2 - 70, 257, "Drag to compare", 10, muted, 140);
          text(*root, left + area - 38, 257, "LIGHT", 10, muted, 40);
          desktopThemePreview(left, 276, area, std::max(110.F, h - 398.F));
        }
      } else {
        const float pw = area - 336;
        themeSourceSummary(left, 176, area);
        button(
            left, 254, 88, "Edit dark",
            [this] {
              colorMode = "dark";
              editingRole.clear();
              invalidate();
            },
            colorMode == "dark", 30);
        button(
            left + 94, 254, 88, "Edit light",
            [this] {
              colorMode = "light";
              editingRole.clear();
              invalidate();
            },
            colorMode == "light", 30);
        button(
            left + 190, 254, 60, "Undo",
            [this] {
              if (themeHistory.undo(palette))
                paletteDraft = true;
              invalidate();
            },
            false, 30);
        button(
            left + 256, 254, 60, "Redo",
            [this] {
              if (themeHistory.redo(palette))
                paletteDraft = true;
              invalidate();
            },
            false, 30);
        text(*root, left, 292, "DARK", 10, muted, 50);
        text(*root, left + pw / 2 - 68, 292, "Drag to compare", 10, muted, 140);
        text(*root, left + pw - 38, 292, "LIGHT", 10, muted, 40);
        const float ph = std::clamp(h - 520.F, 160.F, 540.F);
        desktopThemePreview(left, 312, pw, ph);
        text(*root, left, 322 + ph, "Click a component to edit its colours", 11, muted, pw);
        beginScroll(252, h - 112, 254 + 480 + (themePickerOpen ? 123 : 0));
        renderThemeInspector(left + pw + 20, 254, 316);
        endScroll();
        const float y = ph + 358;
        text(*root, left, y, "Appearance on apply", 12, muted, 145);
        const std::vector<std::string> modes{"dark", "light", "auto"},
            modeLabels{"Dark", "Light", "Automatic"};
        const auto policy = palette["theme"].value("mode_policy", "dark");
        for (int i = 0; i < 3; ++i)
          button(
              left + 150 + i * (pw - 150) / 3, y - 6, (pw - 164) / 3, modeLabels[i],
              [this, mode = modes[i]] {
                rememberTheme();
                setThemePolicy(palette, mode);
                invalidate();
              },
              policy == modes[i], 28);
        text(*root, left, y + 29, "Preview editing does not change the applied appearance.", 10, muted, pw);
      }
    }
  } else if (themeView == "Generate") {
    renderThemeSources(left, area, h);
  } else {
    beginScroll(176, h - 112, 1100 + themeImportReport.value("issues", Json::array()).size() * 68);
    text(*root, left, 184, "Noctalia import / export", 19, ink, area);
    text(*root, left, 214, "Copy saved wallpaper themes and associations. No running Noctalia required.", 12, muted, area);
    button(left, 244, area, "Import Noctalia wallpaper themes", [this] { importThemeUI({}); });
    button(left, 292, (area - 8) / 2, "Import directory…", [this] {
      choose("Import Noctalia configuration or theme bundle", true, false,
             [this](const auto &paths) { importThemeUI({.source = paths.front()}); });
    });
    button(left + (area + 8) / 2, 292, (area - 8) / 2, "Import bundle file…", [this] {
      choose(
          "Import theme bundle", false, false,
          [this](const auto &paths) { importThemeUI({.source = paths.front()}); }, FileKind::ThemeBundle);
    });
    button(left, 340, area, "Export themes to directory…", [this] {
      choose("Export portable themes and Noctalia palettes", true, false, [this](const auto &paths) {
        const auto path = paths.front();
        work([this, path] {
          auto report = exportNoctaliaThemes(path, &alive);
          writeState(path / "export-report.json", report);
          return "Exported to " + path.string() + " · " + std::to_string(report["issues"].size()) +
                 " issues (export-report.json)";
        });
      });
    });
    button(left, 388, area, "Relocate imported wallpaper folder…", [this] {
      choose("Choose the old wallpaper folder", true, false, [this](const auto &old) {
        const auto from = old.front();
        choose("Choose the new wallpaper folder", true, false, [this, from](const auto &next) {
          const auto to = next.front();
          work([from, to] {
            return "Relocated " + std::to_string(relocateThemeAssociations(from, to).size()) +
                   " associations.";
          });
        });
      });
    });
    text(*root, left, 450, "Keep your theme", 20, ink, area);
    themeSourceSummary(left, 486, area);
    fieldButton(left, 582, area - 100, themeName + (editingThemeName ? "│" : ""), [this] {
      editingThemeName = true;
      replaceInput = true;
      editingRole.clear();
      invalidate();
    }, editingThemeName);
    primaryButton(left + area - 92, 582, 92, "Save named", [this] {
      try {
        if (palette.empty())
          throw std::runtime_error("Load or generate a theme first");
        saveNamedPalette(themeName, palette);
        namedPalettes = listNamedPalettes().get<std::vector<std::string>>();
        editingThemeName = false;
        status = "Saved: " + themeName;
      } catch (const std::exception &e) {
        status = e.what();
      }
      invalidate();
    });
    button(left, 632, area, "Associate with selected wallpaper", [this] {
      try {
        if (palette.empty() || filtered.empty())
          throw std::runtime_error("Choose a wallpaper and theme first");
        auto path = items[filtered[selected]].path;
        if (!fs::exists(path))
          throw std::runtime_error("Download or apply this wallpaper first");
        rememberTheme();
        palette["wallpaper"] = path;
        saveWallpaperPalette(path, palette);
        status = "Association saved. Applying this wallpaper restores its theme.";
      } catch (const std::exception &e) {
        status = e.what();
      }
      invalidate();
    });
    paragraph(left, 686,
              "Missing assets and conflicts are retained and reported. Export preserves all roles in the "
              "portable bundle; Noctalia derives some shell roles from its fixed palette inputs.",
              area, 12, 4);
    if (!palette.empty()) {
      text(*root, left, 780, "Apply policy (independent of preview)", 12, muted, area);
      const std::vector<std::string> modes{"dark", "light", "auto"};
      const auto policy = palette["theme"].value("mode_policy", "dark");
      auto at = std::ranges::find(modes, policy);
      dropdownButton(left, 806, area, modes, int(at - modes.begin()), [this, modes](int i) {
        rememberTheme();
        setThemePolicy(palette, modes[i]);
        invalidate();
      });
    }
    text(*root, left, 864, "Relocate missing folders (absolute paths)", 12, muted, area);
    fieldButton(left, 892, area,
           relocationFrom.empty() ? "Old folder path…"
                                  : relocationFrom + (themePathField == "from" ? "│" : ""),
           [this] {
             themePathField = "from";
             replaceInput = true;
             editingThemeName = false;
             editingRole.clear();
             invalidate();
           }, themePathField == "from");
    fieldButton(left, 938, area,
           relocationTo.empty() ? "New folder path…" : relocationTo + (themePathField == "to" ? "│" : ""),
           [this] {
             themePathField = "to";
             replaceInput = true;
             editingThemeName = false;
             editingRole.clear();
             invalidate();
           }, themePathField == "to");
    button(left, 984, area, "Relocate associations", [this] {
      const auto from = relocationFrom, to = relocationTo;
      if (from.empty() || to.empty()) {
        status = "Enter both folder paths.";
        invalidate();
        return;
      }
      work([from, to] {
        return "Relocated " + std::to_string(relocateThemeAssociations(from, to).size()) + " associations.";
      });
    });
    float reportY = 1040;
    for (const auto &issue : themeImportReport.value("issues", Json::array())) {
      paragraph(left, reportY, issue.get<std::string>(), area, 12, 3);
      reportY += 68;
    }
    endScroll();
  }
  text(*root, left, h - 96, status, 12, muted, area);
  primaryButton(left, h - 60, (area - 8) / 2, paletteDraft ? "Save changes" : "Save theme",
         [this] { saveColors(false); });
  button(
      left + (area + 8) / 2, h - 60, (area - 8) / 2, "Theme updates",
      [this] {
        themeTargetsPage = true;
        editingRole.clear();
        invalidate();
      });
}
