#include "portal_backend.h"
#include "portal_preview.h"
#include "wallpaper_service.h"
#include "decoder.h"
#include "process.h"
#include "background_targets.h"
#include <glib-unix.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <iostream>
#include <csignal>

namespace ballpaper {
namespace {
struct Import {
  fs::path path;
  bool keep=false;
  ~Import(){if(!keep && !path.empty()){std::error_code ignored;fs::remove(path,ignored);}}
};
unsigned apply(const std::string& uri,const std::string& app,const std::string& target,bool preview,const std::atomic_bool& alive) {
  if(target!="background")requireBackgroundTarget("lockscreen");
  g_autoptr(GFile) source=g_file_new_for_uri(uri.c_str());
  g_autofree char* local=g_file_get_path(source);
  if(!local)throw std::runtime_error("The wallpaper portal must supply a local file URI");
  const int fd=open(local,O_RDONLY|O_CLOEXEC|O_NONBLOCK);
  if(fd<0)throw std::runtime_error("Cannot open the portal wallpaper");
  struct Fd {int value;~Fd(){close(value);}} input{fd};
  struct stat stat{};
  if(fstat(fd,&stat) || !S_ISREG(stat.st_mode) || stat.st_size<=0 || stat.st_size>128*1024*1024)
    throw std::runtime_error("Portal image must be a regular file of at most 128 MiB");
  const auto directory=statePath().parent_path()/"portal-wallpapers";
  fs::create_directories(directory);fs::permissions(directory,fs::perms::owner_all);
  std::string temporary=(directory/".import-XXXXXX").string();
  const int out=mkstemp(temporary.data());
  if(out<0)throw std::runtime_error("Cannot preserve portal wallpaper");
  Fd output{out};Import imported{temporary};
  g_autoptr(GChecksum) hash=g_checksum_new(G_CHECKSUM_SHA256);
  char buffer[65536];std::size_t total=0;
  while(alive) {
    const auto count=read(fd,buffer,sizeof(buffer));
    if(count<0){if(errno==EINTR)continue;throw std::runtime_error("Cannot read portal wallpaper");}
    if(!count)break;
    total+=count;if(total>128*1024*1024)throw std::runtime_error("Portal wallpaper exceeds 128 MiB");
    g_checksum_update(hash,reinterpret_cast<const guchar*>(buffer),count);
    for(ssize_t written=0;written<count;) {
      const auto n=write(out,buffer+written,count-written);
      if(n<0 && errno==EINTR)continue;
      if(n<=0)throw std::runtime_error("Cannot save portal wallpaper");
      written+=n;
    }
  }
  if(!alive)return 1;
  // Decode before asking for confirmation or queuing a desktop change.
  RasterDecoder decoder;
  if(auto image=decoder.loadFile(imported.path.string(),1024,false);!image)throw std::runtime_error(image.error());
  std::unique_ptr<PreparedBackground> lockscreen;
  if(target!="background")lockscreen=std::make_unique<PreparedBackground>(imported.path,"lockscreen",alive,false);
  if(!alive)return 1;
  if(preview) {
    const auto result=runTool({fs::read_symlink("/proc/self/exe").string(),"--preview",imported.path.string(),app,target},std::chrono::minutes(5),&alive);
    if(result.code==1)return 1;
    if(result.code!=0)throw std::runtime_error("Wallpaper preview failed: "+result.error);
  }
  if(!alive)return 1;
  const auto destination=directory/(std::string(g_checksum_get_string(hash))+".image");
  fs::rename(imported.path,destination);imported.path=destination;
  // A queued image may still be in use even if the requester cancels afterwards.
  imported.keep=true;
  if(target!="lockscreen")applyWallpaper(destination.string(),"*","cover",alive);
  if(lockscreen){lockscreen->refreshConsumer(alive);lockscreen->commit();}
  return 0;
}
}
}
int main(int argc,char** argv) {
  using namespace ballpaper;
  try {
    if(argc==2 && std::string(argv[1])=="--help") {
      std::cout<<"Usage: ballpaper-portal\nXDG wallpaper portal backend, normally D-Bus activated.\n";return 0;
    }
    if(argc==5 && std::string(argv[1])=="--preview")return previewPortalWallpaper(argv[2],argv[3],argv[4]);
    if(argc!=1)throw std::runtime_error("Usage: ballpaper-portal");
    g_autoptr(GError) error=nullptr;
    g_autoptr(GDBusConnection) bus=g_bus_get_sync(G_BUS_TYPE_SESSION,nullptr,&error);
    if(!bus)throw std::runtime_error(error->message);
    g_autoptr(GMainLoop) loop=g_main_loop_new(nullptr,false);
    WallpaperPortalBackend backend(bus,apply);
    const auto owner=g_bus_own_name_on_connection(bus,"org.freedesktop.impl.portal.desktop.ballpaper",G_BUS_NAME_OWNER_FLAGS_NONE,
      nullptr,[](GDBusConnection*,const gchar*,gpointer data){g_main_loop_quit(static_cast<GMainLoop*>(data));},loop,nullptr);
    auto quit=[](gpointer data)->gboolean{g_main_loop_quit(static_cast<GMainLoop*>(data));return G_SOURCE_CONTINUE;};
    const auto term=g_unix_signal_add(SIGTERM,quit,loop),interrupt=g_unix_signal_add(SIGINT,quit,loop);
    g_main_loop_run(loop);
    g_source_remove(term);g_source_remove(interrupt);g_bus_unown_name(owner);
    return 0;
  } catch(const std::exception& e){std::cerr<<"ballpaper-portal: "<<e.what()<<'\n';return 2;}
}
