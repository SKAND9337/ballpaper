#pragma once
#include "model.h"
#include "process.h"
#include <memory>
#include <functional>

namespace ballpaper {
fs::path backgroundImagePath(const std::string& target);
Json backgroundTargetsStatus();
void configureBackgroundTarget(const std::string& target, bool enabled);
void configureBackgroundConsumer(const std::string& target, const std::string& consumer, const std::string& format = "file");
void configureBackgroundAutomation(const std::string& target, bool enabled);
void authorizeGreeterUpdates(const std::atomic_bool& alive);
void configureBackgroundRefresh(const std::vector<std::string>& argv);
void requireBackgroundTarget(const std::string& target);
class PreparedBackground {
public:
  PreparedBackground(const fs::path& source, const std::string& target,
                     const std::atomic_bool& alive, bool adjustments);
  ~PreparedBackground();
  fs::path commit();
  void refreshConsumer(const std::atomic_bool& alive);
  fs::path snapshot();
private:
  fs::path destination, directory;
  std::unique_ptr<SessionLock> lock;
};
// Export is compositor-independent. Greeter publication uses a separate,
// administrator-authorized helper with one fixed system destination.
fs::path exportBackgroundImage(const fs::path& source, const std::string& target,
                               const std::atomic_bool& alive, bool adjustments = true);
fs::path publicGreeterImage();
bool greeterUpdatesReady();
std::string greeterSetupCommand();
Json setBackgroundImage(const fs::path& source, const std::string& target,
                        const std::atomic_bool& alive, bool adjustments = true,
                        const std::function<void()>& beforePublish = {});
std::string backgroundSetup(const std::string& application);
}
