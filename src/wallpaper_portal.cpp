#include "wallpaper_portal.h"
#include <gio/gio.h>
#include <gio/gunixfdlist.h>
#include <algorithm>
#include <chrono>
#include <fcntl.h>
#include <stdexcept>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

namespace ballpaper {
namespace {
constexpr auto desktop = "org.freedesktop.portal.Desktop";
struct Reply { std::string handle; bool done=false; unsigned code=2; bool vanished=false; };
void response(GDBusConnection*, const gchar*, const gchar* path, const gchar*, const gchar*, GVariant* args, gpointer data) {
  auto& reply=*static_cast<Reply*>(data);
  if(reply.handle!=path)return;
  g_variant_get_child(args,0,"u",&reply.code);reply.done=true;
}
void ownerChanged(GDBusConnection*,const gchar*,const gchar*,const gchar*,const gchar*,GVariant* args,gpointer data) {
  const char *name,*previous,*next;g_variant_get(args,"(&s&s&s)",&name,&previous,&next);
  if(*previous && !*next)static_cast<Reply*>(data)->vanished=true;
}
}
bool setPortalWallpaper(const std::filesystem::path& file,const std::string& target,const std::atomic_bool& alive) {
  if(target!="background" && target!="lockscreen" && target!="both")throw std::runtime_error("Unknown portal wallpaper target");
  if(!alive)return false;
  const int fd=open(file.c_str(),O_RDONLY|O_CLOEXEC|O_NONBLOCK);
  if(fd<0)throw std::runtime_error("Cannot open wallpaper file");
  struct Fd {int fd;~Fd(){close(fd);}} fileGuard{fd};
  struct stat stat{};
  if(fstat(fd,&stat) || !S_ISREG(stat.st_mode) || !stat.st_size || stat.st_size>128*1024*1024)
    throw std::runtime_error("Portal wallpaper must be a nonempty regular image file of at most 128 MiB");
  auto* context=g_main_context_new();g_main_context_push_thread_default(context);
  struct Context {GMainContext* p;~Context(){g_main_context_pop_thread_default(p);g_main_context_unref(p);}} guard{context};
  g_autoptr(GError) error=nullptr;
  g_autoptr(GDBusConnection) bus=g_bus_get_sync(G_BUS_TYPE_SESSION,nullptr,&error);
  auto fail=[&]{throw std::runtime_error(std::string("Wallpaper portal: ")+(error?error->message:"request failed"));};
  if(!bus)fail();
  static std::atomic_uint sequence=0;
  const auto token="ballpaper_wallpaper_"+std::to_string(getpid())+"_"+std::to_string(++sequence);
  std::string sender=g_dbus_connection_get_unique_name(bus);sender.erase(0,1);std::replace(sender.begin(),sender.end(),'.','_');
  Reply reply{"/org/freedesktop/portal/desktop/request/"+sender+"/"+token};
  // Subscribe before the call, including backends returning a different handle.
  const auto subscription=g_dbus_connection_signal_subscribe(bus,desktop,"org.freedesktop.portal.Request",
    "Response",nullptr,nullptr,G_DBUS_SIGNAL_FLAGS_NONE,response,&reply,nullptr);
  struct Subscription {GDBusConnection* bus;guint id;~Subscription(){g_dbus_connection_signal_unsubscribe(bus,id);}} sub{bus,subscription};
  const auto watch=g_dbus_connection_signal_subscribe(bus,"org.freedesktop.DBus","org.freedesktop.DBus","NameOwnerChanged",
    "/org/freedesktop/DBus",desktop,G_DBUS_SIGNAL_FLAGS_NONE,ownerChanged,&reply,nullptr);
  Subscription ownerSub{bus,watch};
  g_autoptr(GUnixFDList) fds=g_unix_fd_list_new();
  const int index=g_unix_fd_list_append(fds,fd,&error);if(index<0)fail();
  GVariantBuilder options;g_variant_builder_init(&options,G_VARIANT_TYPE_VARDICT);
  g_variant_builder_add(&options,"{sv}","handle_token",g_variant_new_string(token.c_str()));
  g_variant_builder_add(&options,"{sv}","show-preview",g_variant_new_boolean(true));
  g_variant_builder_add(&options,"{sv}","set-on",g_variant_new_string(target.c_str()));
  g_autoptr(GVariant) result=g_dbus_connection_call_with_unix_fd_list_sync(bus,desktop,"/org/freedesktop/portal/desktop",
    "org.freedesktop.portal.Wallpaper","SetWallpaperFile",g_variant_new("(sha{sv})","",index,&options),
    G_VARIANT_TYPE("(o)"),G_DBUS_CALL_FLAGS_NONE,5000,fds,nullptr,nullptr,&error);
  if(!result)fail();
  const char* actual;g_variant_get(result,"(&o)",&actual);reply.handle=actual;
  const auto deadline=std::chrono::steady_clock::now()+std::chrono::minutes(5);
  while(alive && !reply.done && !reply.vanished && !g_dbus_connection_is_closed(bus) && std::chrono::steady_clock::now()<deadline) {
    while(g_main_context_iteration(context,false)){}
    if(!reply.done)std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  if(!reply.done) {
    g_autoptr(GVariant) closed=g_dbus_connection_call_sync(bus,desktop,reply.handle.c_str(),"org.freedesktop.portal.Request",
      "Close",nullptr,nullptr,G_DBUS_CALL_FLAGS_NONE,1000,nullptr,nullptr);
    if(!alive)return false;
    throw std::runtime_error("Wallpaper portal disconnected or timed out");
  }
  if(reply.code>1)throw std::runtime_error("The wallpaper portal could not set the image (the requested target may be unsupported)");
  return reply.code==0;
}
}
