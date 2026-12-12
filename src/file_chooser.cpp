#include "file_chooser.h"
#include <gio/gio.h>
#include <algorithm>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <thread>
#include <unistd.h>
namespace ballpaper {
namespace {
struct Reply { bool done=false; unsigned code=2; std::vector<std::filesystem::path> paths; };
void response(GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*, GVariant* args, gpointer data) {
  auto& reply=*static_cast<Reply*>(data);
  GVariant* results=nullptr;
  g_variant_get(args,"(u@a{sv})",&reply.code,&results);
  if(auto* uris=g_variant_lookup_value(results,"uris",G_VARIANT_TYPE("as"))) {
    GVariantIter iter;g_variant_iter_init(&iter,uris);const char* uri;
    while(g_variant_iter_next(&iter,"&s",&uri)) {
      if(auto* file=g_filename_from_uri(uri,nullptr,nullptr)){reply.paths.emplace_back(file);g_free(file);}
    }
    g_variant_unref(uris);
  }
  g_variant_unref(results);reply.done=true;
}
}
std::vector<std::filesystem::path> chooseFiles(const std::string& title,bool folder,bool multiple,
    const std::filesystem::path& initial,const std::atomic_bool& alive,FileKind kind) {
  auto* context=g_main_context_new();g_main_context_push_thread_default(context);
  struct Context { GMainContext* p; ~Context(){g_main_context_pop_thread_default(p);g_main_context_unref(p);} } guard{context};
  GError* error=nullptr;
  std::unique_ptr<GDBusConnection,decltype(&g_object_unref)> bus(g_bus_get_sync(G_BUS_TYPE_SESSION,nullptr,&error),g_object_unref);
  auto fail=[&]{std::string message=error?error->message:"No desktop file chooser available";g_clear_error(&error);throw std::runtime_error("File chooser: "+message);};
  if(!bus)fail();
  static std::atomic_uint sequence=0;
  const auto token="ballpaper_"+std::to_string(getpid())+"_"+std::to_string(++sequence);
  std::string sender=g_dbus_connection_get_unique_name(bus.get());
  sender.erase(0,1);std::replace(sender.begin(),sender.end(),'.','_');
  std::string handle="/org/freedesktop/portal/desktop/request/"+sender+"/"+token;
  Reply reply;
  auto subscribe=[&]{return g_dbus_connection_signal_subscribe(bus.get(),"org.freedesktop.portal.Desktop",
      "org.freedesktop.portal.Request","Response",handle.c_str(),nullptr,G_DBUS_SIGNAL_FLAGS_NONE,response,&reply,nullptr);};
  auto subscription=subscribe();
  GVariantBuilder options;g_variant_builder_init(&options,G_VARIANT_TYPE_VARDICT);
  g_variant_builder_add(&options,"{sv}","handle_token",g_variant_new_string(token.c_str()));
  g_variant_builder_add(&options,"{sv}","multiple",g_variant_new_boolean(multiple));
  g_variant_builder_add(&options,"{sv}","directory",g_variant_new_boolean(folder));
  g_variant_builder_add(&options,"{sv}","accept_label",g_variant_new_string(folder?"Choose folder":"Select"));
  if(!initial.empty())g_variant_builder_add(&options,"{sv}","current_folder",g_variant_new_bytestring(initial.c_str()));
  if(!folder) {
    GVariantBuilder filters,types;
    g_variant_builder_init(&filters,G_VARIANT_TYPE("a(sa(us))"));g_variant_builder_init(&types,G_VARIANT_TYPE("a(us)"));
    if(kind==FileKind::ThemeBundle){g_variant_builder_add(&types,"(us)",0,"*.json");g_variant_builder_add(&types,"(us)",0,"*.toml");}
    else if(kind==FileKind::LookPack)g_variant_builder_add(&types,"(us)",0,"*.toml");
    else {g_variant_builder_add(&types,"(us)",1,"image/*");g_variant_builder_add(&types,"(us)",1,"video/*");}
    g_variant_builder_add(&filters,"(sa(us))",kind==FileKind::ThemeBundle?"Theme bundles":kind==FileKind::LookPack?"Ballpaper look packs":"Images and videos",&types);
    g_variant_builder_add(&options,"{sv}","filters",g_variant_builder_end(&filters));
  }
  auto* result=g_dbus_connection_call_sync(bus.get(),"org.freedesktop.portal.Desktop","/org/freedesktop/portal/desktop",
      "org.freedesktop.portal.FileChooser","OpenFile",g_variant_new("(ssa{sv})","",title.c_str(),&options),
      G_VARIANT_TYPE("(o)"),G_DBUS_CALL_FLAGS_NONE,5000,nullptr,&error);
  if(!result){g_dbus_connection_signal_unsubscribe(bus.get(),subscription);fail();}
  const char* actual;g_variant_get(result,"(&o)",&actual);
  if(handle!=actual){g_dbus_connection_signal_unsubscribe(bus.get(),subscription);handle=actual;subscription=subscribe();}
  g_variant_unref(result);
  while(alive && !reply.done) {
    while(g_main_context_iteration(context,false)){}
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  g_dbus_connection_signal_unsubscribe(bus.get(),subscription);
  if(!reply.done)g_dbus_connection_call(bus.get(),"org.freedesktop.portal.Desktop",handle.c_str(),
      "org.freedesktop.portal.Request","Close",nullptr,nullptr,G_DBUS_CALL_FLAGS_NONE,1000,nullptr,nullptr,nullptr);
  if(reply.done && reply.code>1)throw std::runtime_error("The desktop file chooser could not complete this request.");
  return reply.code==0?reply.paths:std::vector<std::filesystem::path>{};
}
}
