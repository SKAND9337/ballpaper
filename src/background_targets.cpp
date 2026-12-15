#include "background_targets.h"
#include "decoder.h"
#include "process.h"
#include "settings.h"
#include <gio/gio.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fstream>

namespace ballpaper {
namespace {
void validateTarget(const std::string& target) {
  if(target!="lockscreen" && target!="greeter")throw std::runtime_error("Background target must be lockscreen or greeter");
}
fs::path preferences(){return settingsPath("backgrounds.toml");}
Json load(){return readSettings(preferences());}
fs::path trustedPublisher() {
  // Resolve the sibling of the running installed binary, never an executable
  // supplied by a wallpaper, a portal requester, or a writable PATH entry.
  auto path=fs::canonical(fs::read_symlink("/proc/self/exe").parent_path()/"ballpaper-greeter-publish");
  struct stat info{};
  for(auto part=path;!part.empty();part=part.parent_path()) {
    if(lstat(part.c_str(),&info) || info.st_uid!=0 ||
       ((info.st_mode & 0022) && !(S_ISDIR(info.st_mode) && (info.st_mode & S_ISVTX))))
      throw std::runtime_error("Install Ballpaper's greeter publisher system-wide before applying a login background");
    // Root-owned sticky directories (notably /nix/store) protect their
    // root-owned children from replacement even when the directory is writable.
    if(part==path && (!S_ISREG(info.st_mode) || access(part.c_str(),X_OK)))
      throw std::runtime_error("Greeter publisher is not an executable file");
    if(part==part.root_path())break;
  }
  return path;
}
}
fs::path backgroundImagePath(const std::string& target) {
  validateTarget(target);
  return statePath().parent_path()/"backgrounds"/(target+".png");
}
Json backgroundTargetsStatus() {
  const auto config=load();Json result=Json::object();
  for(const auto* target:{"lockscreen","greeter"}) {
    const auto path=backgroundImagePath(target);
    result[target]={{"enabled",config.value(target,Json::object()).value("enabled",false)},
      {"image",path.string()},{"exported",fs::is_regular_file(path)}};
  }
  result["greeter"]["published_image"]="/var/lib/ballpaper/greeter.png";
  result["greeter"]["authorization_required"]=true;
  result["lockscreen"]["refresh_argv"]=config.value("lockscreen",Json::object()).value("refresh_argv",Json::array());
  return result;
}
void configureBackgroundRefresh(const std::vector<std::string>& argv) {
  if(argv.size()>64)throw std::runtime_error("Too many refresh arguments");
  for(const auto& arg:argv)if(arg.size()>8192 || arg.find('\0')!=std::string::npos)throw std::runtime_error("Invalid refresh argument");
  if(!argv.empty() && argv.front().empty())throw std::runtime_error("Refresh executable cannot be empty");
  fs::create_directories(preferences().parent_path());SessionLock lock(preferences().string()+".lock");
  if(!lock.acquired())throw std::runtime_error("Background settings are being changed by another process");
  auto config=load();config["lockscreen"]["refresh_argv"]=argv;writeSettings(preferences(),config);
}
void configureBackgroundTarget(const std::string& target,bool enabled) {
  validateTarget(target);fs::create_directories(preferences().parent_path());SessionLock lock(preferences().string()+".lock");
  if(!lock.acquired())throw std::runtime_error("Background settings are being changed by another process");
  auto config=load();config[target]["enabled"]=enabled;writeSettings(preferences(),config);
}
void requireBackgroundTarget(const std::string& target) {
  validateTarget(target);
  if(!load().value(target,Json::object()).value("enabled",false))
    throw std::runtime_error("Configure your "+target+" to read Ballpaper's image, then enable that background target");
}
PreparedBackground::PreparedBackground(const fs::path& source,const std::string& target,const std::atomic_bool& alive,bool adjustments) {
  validateTarget(target);
  if(!alive)throw std::runtime_error("Background export cancelled");
  if(!fs::is_regular_file(source))throw std::runtime_error("Background source must be a local image or video");
  destination=backgroundImagePath(target);fs::create_directories(destination.parent_path());
  fs::permissions(destination.parent_path(),fs::perms::owner_all);
  lock=std::make_unique<SessionLock>(destination.string()+".lock");
  if(!lock->acquired())throw std::runtime_error("This background is being updated by another process");
  if(fs::exists(destination) && !fs::is_regular_file(destination))throw std::runtime_error("Background destination is not an image file");
  std::string temp=(destination.parent_path()/".export-XXXXXX").string();
  if(!mkdtemp(temp.data()))throw std::runtime_error("Cannot stage background image");
  directory=temp;
  try {
    exportAdjustedImage(source,directory/"image.png",adjustments?loadImageAdjustments(source):ImageAdjustments{});
    if(!alive)throw std::runtime_error("Background export cancelled");
  }catch(...){std::error_code error;fs::remove_all(directory,error);throw;}
}
PreparedBackground::~PreparedBackground(){std::error_code error;if(!directory.empty())fs::remove_all(directory,error);}
fs::path PreparedBackground::snapshot() {
  g_autoptr(GChecksum) hash=g_checksum_new(G_CHECKSUM_SHA256);
  std::ifstream input(directory/"image.png",std::ios::binary);char bytes[65536];
  while(input.read(bytes,sizeof(bytes)) || input.gcount())g_checksum_update(hash,reinterpret_cast<const guchar*>(bytes),input.gcount());
  if(!input.eof())throw std::runtime_error("Cannot read background snapshot");
  const auto path=destination.parent_path()/(destination.stem().string()+"-"+std::string(g_checksum_get_string(hash))+".png");
  if(link((directory/"image.png").c_str(),path.c_str()) && errno!=EEXIST)throw std::runtime_error("Cannot preserve background snapshot");
  return path;
}
fs::path PreparedBackground::commit() {
  fs::rename(directory/"image.png",destination);
  return destination;
}
void PreparedBackground::refreshConsumer(const std::atomic_bool& alive) {
  if(destination!=backgroundImagePath("lockscreen"))return;
  auto args=load().value("lockscreen",Json::object()).value("refresh_argv",std::vector<std::string>{});
  if(args.empty())return;
  const auto image=snapshot().string();
  for(auto& arg:args) {
    if(arg=="{image}")arg=image;
    else if(arg=="{image:toml}")arg=Json(image).dump();
  }
  const auto result=runTool(args,std::chrono::seconds(15),&alive);
  if(result.code || result.output.starts_with("error:"))throw std::runtime_error("Lock screen refresh failed: "+(result.error+result.output).substr(0,220));
}
fs::path exportBackgroundImage(const fs::path& source,const std::string& target,const std::atomic_bool& alive,bool adjustments) {
  PreparedBackground prepared(source,target,alive,adjustments);return prepared.commit();
}
std::string greeterPublishCommand(const fs::path& image) {
  const auto publisher=trustedPublisher();
  const auto quote=[](const std::string& value) {
    // One shell word even when XDG paths contain quotes or shell metacharacters.
    if(value.find_first_of("\r\n")!=std::string::npos)throw std::runtime_error("Command paths cannot contain a line break");
    std::string result="'";for(const auto c:value)result+=c=='\''?"'\\''":std::string(1,c);
    return result+"'";
  };
  return "sudo -- "+quote(publisher.string())+" --publish "+quote(fs::absolute(image).string());
}
Json setBackgroundImage(const fs::path& source,const std::string& target,const std::atomic_bool& alive,bool adjustments) {
  requireBackgroundTarget(target);
  PreparedBackground prepared(source,target,alive,adjustments);
  if(target=="greeter") {
    // Keep the reviewed image stable even if the user prepares another one
    // before pasting this command into their terminal.
    const auto snapshot=prepared.snapshot();
    const auto command=greeterPublishCommand(snapshot);
    prepared.commit();
    return {{"ok",true},{"target",target},{"published",false},{"exported_image",snapshot.string()},
      {"published_image","/var/lib/ballpaper/greeter.png"},{"command",command},
      {"next_step","Run this command in a terminal to publish the login background."}};
  }
  prepared.refreshConsumer(alive);
  const auto path=prepared.commit();
  return {{"ok",true},{"target",target},{"image",path.string()},
    {"takes_effect","when the consumer reloads its background; running programs may cache images"}};
}
std::string backgroundSetup(const std::string& app) {
  const auto lock=backgroundImagePath("lockscreen").string();
  if(lock.find_first_of("\r\n")!=std::string::npos)throw std::runtime_error("Background path cannot contain a line break");
  if(app=="swaylock")return "# Merge into ~/.config/swaylock/config\nimage="+lock+"\nscaling=fill\n";
  if(app=="hyprlock")return "# Set path in your existing background block; retain your authentication widgets.\nbackground {\n    path = "+lock+"\n}\n";
  if(app=="regreet")return "# Merge into /etc/greetd/regreet.toml\n[background]\npath = \"/var/lib/ballpaper/greeter.png\"\nfit = \"Cover\"\n";
  if(app=="sddm")return "# For themes supporting the background key, merge into theme.conf.user\n[General]\nbackground=/var/lib/ballpaper/greeter.png\n";
  if(app=="noctalia")return "# Merge into Noctalia's configuration\n[lockscreen]\nwallpaper = "+Json(lock).dump()+"\nblurred_desktop = false\n";
  if(app=="noctalia-greeter")return "# Merge into the greeter's declarative configuration\n[appearance.wallpaper]\npath = \"/var/lib/ballpaper/greeter.png\"\nfill_mode = \"crop\"\n";
  throw std::runtime_error("Setup supports swaylock, hyprlock, regreet, sddm, noctalia and noctalia-greeter");
}
}
