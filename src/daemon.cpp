#include "background.h"
#include "ipc.h"
#include "video.h"
#include "layout_style.h"
#include "theme_targets.h"
#include "core/deferred_call.h"
#include <iostream>
#include <map>
#include <set>

namespace ballpaper {
class Daemon final : public PollSource {
public:
  Daemon() : state(readState(statePath())), server([this](const Json& value) { return handle(value); }) {
    if (!runtime.connection.extension<BackgroundShell>().manager)
      throw std::runtime_error("This compositor does not advertise wlr-layer-shell");
    runtime.connection.setOutputChangeCallback([this] {
      if (!refreshQueued) { refreshQueued = true; DeferredCall::callLater([this] { refreshQueued = false; refresh(); }); }
    });
    refresh();
  }
  ~Daemon() { runtime.connection.setOutputChangeCallback({}); }
  void run() { runtime.run([] { return true; }, this); }
  int pollTimeoutMs() const override {
    int timeout = server.timeout();
    for (const auto& [name, slot] : slots) for (const auto* video : {slot.video.get(), slot.pendingVideo.get()}) if (video) {
      const int value = video->timeout();
      if (value >= 0) timeout = timeout < 0 ? value : std::min(timeout, value);
    }
    return timeout;
  }
  void dispatch(const std::vector<pollfd>& fds, std::size_t start) override {
    server.dispatch(fds, start);
    for (auto& [name, slot] : slots) {
      if (slot.pendingVideo) {
        slot.pendingVideo->tick();
        if (!slot.pendingVideo->error.empty()) {
          slot.error = slot.pendingVideo->error; slot.pendingVideo.reset(); slot.pending = nullptr;
        } else if (slot.pendingVideo->ready()) {
          slot.video = std::move(slot.pendingVideo); slot.background.reset();
          const auto assignment = slot.pending; complete(name, assignment);
        }
      }
      if (slot.video) {
        slot.video->tick();
        if (!slot.video->error.empty()) { slot.error = slot.video->error; slot.video.reset(); }
      }
    }
  }
protected:
  void doAddPollFds(std::vector<pollfd>& fds) override {
    server.addFds(fds);
    for (const auto& [name, slot] : slots) for (const auto* video : {slot.video.get(), slot.pendingVideo.get()})
      if (video) video->addFds(fds);
  }
private:
  struct Slot {
    std::unique_ptr<Background> background;
    std::unique_ptr<Video> video, pendingVideo;
    Json current, pending;
    std::uint64_t themeRequest = 0;
    std::string error;
  };
  Runtime runtime;
  Json state;
  std::map<std::string, Slot> slots;
  Server server;
  ThemeFollower themes;
  std::uint64_t themeRequest = 0;
  bool refreshQueued = false;
  static std::string name(const WaylandOutput& output) {
    return output.connectorName.empty() ? output.interfaceName : output.connectorName;
  }
  void refresh() {
    std::set<std::string> present;
    for (const auto& output : runtime.connection.outputs()) if (output.hasUsableGeometry()) present.insert(name(output));
    std::erase_if(slots, [&present](const auto& item) { return !present.contains(item.first); });
    for (const auto& output : runtime.connection.outputs()) {
      const auto key = name(output);
      if (!output.hasUsableGeometry() || slots.contains(key)) continue;
      slots.try_emplace(key);
      if (state["outputs"].contains(key)) {
        try { apply(key, state["outputs"][key], false); }
        catch (const std::exception& e) { slots.at(key).error = e.what(); slots.at(key).pending = nullptr; }
      }
    }
    runtime.textures.trimUnused();
  }
  void apply(const std::string& outputName, const Json& assignment, bool present = true, std::uint64_t requestId = 0) {
    auto& slot = slots.at(outputName);
    slot.pendingVideo.reset();
    if (slot.background) slot.background->cancelPending();
    slot.error.clear(); slot.pending = assignment; slot.themeRequest = requestId;
    if (isVideo(assignment.at("path").get<std::string>())) {
      slot.pendingVideo = std::make_unique<Video>(outputName, assignment);
      return;
    }
    if (!slot.background || !slot.background->running()) {
      const auto& outputs = runtime.connection.outputs();
      auto it = std::find_if(outputs.begin(), outputs.end(), [&](const auto& output) { return name(output) == outputName; });
      if (it == outputs.end()) throw std::runtime_error("Output disconnected");
      slot.background = std::make_unique<Background>(runtime, it->output);
    }
    slot.background->apply(assignment.at("path"), assignment.at("mode"), [this, outputName, assignment](bool success) {
      auto it = slots.find(outputName);
      if (it == slots.end()) return;
      auto& slot = it->second;
      slot.pending = nullptr;
      if (success) {
        slot.video.reset(); complete(outputName, assignment);
      } else slot.error = "Could not decode image; previous wallpaper retained";
      DeferredCall::callLater([this] { runtime.textures.trimUnused(); });
    },assignment.value("picker", ""), present);
  }
  void complete(const std::string& name, const Json& assignment) {
    auto& slot = slots.at(name);
    slot.current = assignment; slot.pending = nullptr;
    state["outputs"][name] = assignment;
    try { writeState(statePath(), state); }
    catch (const std::exception& e) { slot.error = e.what(); }
    if (slot.themeRequest) themes.applied(assignment.at("path").get<std::string>(), slot.themeRequest);
  }
  Json handle(const Json& request) {
    if (!request.is_object()) return failure("Expected an object");
    const auto command = request.value("command", "");
    if (command == "outputs" || command == "status") {
      Json outputs = Json::array();
      for (const auto& output : runtime.connection.outputs()) {
        const auto key = name(output);
        Json row{{"name", key}, {"width", output.effectiveLogicalWidth()}, {"height", output.effectiveLogicalHeight()}, {"scale", output.configuredScale()}};
        if (const auto it = slots.find(key); it != slots.end()) {
          row["current"] = it->second.current; row["pending"] = it->second.pending;
          row["error"] = it->second.error;
          row["running"] = (it->second.background && it->second.background->running())
            || (it->second.video && it->second.video->running());
        }
        outputs.push_back(row);
      }
      return {{"ok", true}, {"outputs", outputs}, {"theme", themes.status()}};
    }
    if (command != "apply" && command != "stop" && command != "playback") return failure("Unknown command");
    const auto target = request.value("output", "*");
    if (target != "*" && !slots.contains(target)) return failure("Output not found: " + target);
    if (command == "playback") {
      const auto property = request.at("property").get<std::string>();
      const auto value = request.at("value");
      if ((property == "pause" || property == "mute") ? !value.is_boolean()
          : property != "volume" || !value.is_number_integer() || value.get<int>() < 0 || value.get<int>() > 100)
        return failure("Use pause/mute with a boolean or volume with an integer from 0 to 100");
      int changed = 0;
      for (auto& [key, slot] : slots) if ((target == "*" || key == target) && slot.video && slot.video->ready()) {
        slot.video->control(property, value);
        slot.current[property == "pause" ? "paused" : property == "mute" ? "muted" : "volume"] = value;
        state["outputs"][key] = slot.current; ++changed;
      }
      if (!changed) return failure("No playing video on the selected display(s)");
      writeState(statePath(), state);
      return {{"ok", true}, {"changed", changed}};
    }
    if (command == "stop") {
      for (auto& [key, slot] : slots) if (target == "*" || key == target) slot = {};
      if (target == "*") state["outputs"] = Json::object(); else state["outputs"].erase(target);
      writeState(statePath(), state); runtime.textures.trimUnused();
      return {{"ok", true}};
    }
    const auto mode = request.value("mode", "cover");
    if (!validMode(mode)) return failure("Unknown fit mode");
    const auto path = fs::path(request.at("path").get<std::string>());
    if (!path.is_absolute() || !fs::is_regular_file(path)) return failure("Image must be an existing absolute file path");
    if (slots.empty()) return failure("No outputs available");
    // Explicit apply also reloads a file edited in place (including a previously failed decode).
    runtime.textures.invalidatePath(path.string());
    const auto picker=request.value("picker", "");
    if(!picker.empty() && std::ranges::find(galleryIds,picker)==galleryIds.end())return failure("Unknown picker layout");
    Json assignment{{"picker",picker},{"path", path.string()}, {"mode", mode}, {"media", isVideo(path) ? "video" : "image"}};
    if (isVideo(path)) { assignment["paused"] = false; assignment["muted"] = true; assignment["volume"] = 50; }
    const auto requestId = ++themeRequest;
    for (auto& [key, slot] : slots) if (target == "*" || target == key) {
      try { apply(key, assignment, request.value("present", true), requestId); }
      catch (const std::exception& e) { slot.pending = nullptr; slot.error = e.what(); }
    }
    return {{"ok", true}, {"queued", true}, {"message", "Decoding; inspect status for completion"}};
  }
};
}
int main(int argc, char** argv) {
  if (argc == 2 && std::string(argv[1]) == "--help") {
    std::cout << "Usage: ballpaperd\nForeground wallpaper service; restores Ballpaper assignments. Stop with SIGINT/SIGTERM.\n"; return 0;
  }
  if (argc != 1) { std::cerr << "Usage: ballpaperd\n"; return 1; }
  try { ballpaper::Daemon daemon; daemon.run(); return 0; }
  catch (const std::exception& e) { std::cerr << "ballpaperd: " << e.what() << '\n'; return 1; }
}
