#include "wallpaper_portal.h"
#include "portal_backend.h"
#include <gio/gunixfdlist.h>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <thread>
#include <unistd.h>
using namespace ballpaper;
namespace fs=std::filesystem;
namespace {
constexpr auto name="org.freedesktop.impl.portal.desktop.ballpaper";
constexpr auto object="/org/freedesktop/portal/desktop";
std::atomic_bool running=true,ready=false,hold=false,entered=false,closed=false;
std::atomic_uint resultCode=0,calls=0;
std::string received,application,receivedTarget;
bool previewSeen=false;
fs::path temporary;
GDBusNodeInfo* info;
unsigned pendingCount=0;
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
void access(GDBusConnection*,const gchar*,const gchar*,const gchar*,const gchar*,GVariant*,GDBusMethodInvocation* call,gpointer) {
  GVariantBuilder results;g_variant_builder_init(&results,G_VARIANT_TYPE_VARDICT);
  g_dbus_method_invocation_return_value(call,g_variant_new("(ua{sv})",0u,&results));
}
void own(GDBusConnection* bus,const char* name) {
  g_autoptr(GVariant) result=g_dbus_connection_call_sync(bus,"org.freedesktop.DBus","/org/freedesktop/DBus","org.freedesktop.DBus",
    "RequestName",g_variant_new("(su)",name,0u),nullptr,G_DBUS_CALL_FLAGS_NONE,1000,nullptr,nullptr);
  require(result,"Cannot acquire test bus name");
}
struct Pending {GDBusConnection* bus;std::string path,sender;guint registration;};
void close(GDBusConnection* bus,const gchar*,const gchar* path,const gchar*,const gchar*,GVariant*,GDBusMethodInvocation* call,gpointer) {
  closed=true;
  g_dbus_connection_call(bus,name,path,"org.freedesktop.impl.portal.Request","Close",nullptr,nullptr,G_DBUS_CALL_FLAGS_NONE,1000,nullptr,nullptr,nullptr);
  g_dbus_method_invocation_return_value(call,nullptr);
}
void done(GObject* source,GAsyncResult* result,gpointer data) {
  std::unique_ptr<Pending> pending(static_cast<Pending*>(data));
  g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(source),result,nullptr);
  unsigned code=2;if(reply)g_variant_get(reply,"(u)",&code);
  GVariantBuilder values;g_variant_builder_init(&values,G_VARIANT_TYPE_VARDICT);
  g_dbus_connection_emit_signal(pending->bus,pending->sender.c_str(),pending->path.c_str(),"org.freedesktop.portal.Request","Response",g_variant_new("(ua{sv})",code,&values),nullptr);
  g_dbus_connection_unregister_object(pending->bus,pending->registration);
  --pendingCount;
}
void method(GDBusConnection* bus,const gchar* sender,const gchar*,const gchar*,const gchar*,GVariant* args,GDBusMethodInvocation* call,gpointer) {
  const char* parent;int index;g_autoptr(GVariant) options=nullptr;
  g_variant_get(args,"(&sh@a{sv})",&parent,&index,&options);
  const auto path=std::string("/org/freedesktop/portal/desktop/request/alternate/r")+std::to_string(++calls);
  auto* fds=g_dbus_message_get_unix_fd_list(g_dbus_method_invocation_get_message(call));
  const int fd=g_unix_fd_list_get(fds,index,nullptr);
  require(fd>=0,"No wallpaper descriptor received");
  const auto file=temporary/"portal copy.png";
  std::ofstream output(file,std::ios::binary);char buffer[65536];ssize_t count;
  while((count=read(fd,buffer,sizeof(buffer)))>0)output.write(buffer,count);
  ::close(fd);output.close();
  static const GDBusInterfaceVTable table{close,nullptr,nullptr,{}};
  auto* pending=new Pending{bus,path,sender,0};
  ++pendingCount;
  pending->registration=g_dbus_connection_register_object(bus,path.c_str(),info->interfaces[1],&table,nullptr,nullptr,nullptr);
  g_dbus_method_invocation_return_value(call,g_variant_new("(o)",path.c_str()));
  g_autofree char* uri=g_filename_to_uri(file.c_str(),nullptr,nullptr);
  g_dbus_connection_call(bus,name,object,"org.freedesktop.impl.portal.Wallpaper","SetWallpaperURI",
    g_variant_new("(osss@a{sv})",path.c_str(),"test.application",parent,uri,g_variant_ref(options)),G_VARIANT_TYPE("(u)"),G_DBUS_CALL_FLAGS_NONE,310000,nullptr,done,pending);
}
}
int main(int argc,char** argv) {
  const bool serve=argc==2 && std::string(argv[1])=="--serve";
  const bool accessOnly=argc==2 && std::string(argv[1])=="--access";
  g_autofree char* directory=g_dir_make_tmp("ballpaper-portal-test-XXXXXX",nullptr);temporary=directory;
  auto* testBus=g_test_dbus_new(G_TEST_DBUS_NONE);
  if(const char* services=g_getenv("BALLPAPER_TEST_SERVICE_DIR"))g_test_dbus_add_service_dir(testBus,services);
  g_test_dbus_up(testBus);
  const auto address=std::string(g_test_dbus_get_bus_address(testBus));
  if(argc==2 && std::string(argv[1])=="--bus") {
    std::cout<<address<<std::endl;std::string line;std::getline(std::cin,line);
    g_test_dbus_down(testBus);g_object_unref(testBus);fs::remove_all(temporary);return 0;
  }
  auto server=std::async(std::launch::async,[&]{
    auto* context=g_main_context_new();g_main_context_push_thread_default(context);
    auto* bus=g_dbus_connection_new_for_address_sync(address.c_str(),GDBusConnectionFlags(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT|G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),nullptr,nullptr,nullptr);
    own(bus,accessOnly?"org.freedesktop.impl.portal.desktop.testaccess":"org.freedesktop.portal.Desktop");
    info=g_dbus_node_info_new_for_xml(R"(<node><interface name="org.freedesktop.portal.Wallpaper"><method name="SetWallpaperFile"><arg type="s" direction="in"/><arg type="h" direction="in"/><arg type="a{sv}" direction="in"/><arg type="o" direction="out"/></method></interface><interface name="org.freedesktop.portal.Request"><method name="Close"/></interface><interface name="org.freedesktop.impl.portal.Access"><method name="AccessDialog"><arg type="o" direction="in"/><arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="a{sv}" direction="in"/><arg type="u" direction="out"/><arg type="a{sv}" direction="out"/></method></interface></node>)",nullptr);
    static const GDBusInterfaceVTable table{method,nullptr,nullptr,{}};
    static const GDBusInterfaceVTable accessTable{access,nullptr,nullptr,{}};
    const auto registration=g_dbus_connection_register_object(bus,object,info->interfaces[accessOnly?2:0],accessOnly?&accessTable:&table,nullptr,nullptr,nullptr);
    {
      std::unique_ptr<WallpaperPortalBackend> backend;
      if(!serve && !accessOnly){
        own(bus,name);
        backend=std::make_unique<WallpaperPortalBackend>(bus,[](const std::string& uri,const std::string& app,const std::string& target,bool preview,const std::atomic_bool& alive){
          g_autofree char* path=g_filename_from_uri(uri.c_str(),nullptr,nullptr);
          received=std::string(std::istreambuf_iterator<char>(std::ifstream(path).rdbuf()),{});application=app;previewSeen=preview;
          receivedTarget=target;entered=true;
          while(hold && alive)std::this_thread::sleep_for(std::chrono::milliseconds(2));
          return resultCode.load();
        });
      }
      ready=true;
      while(running){while(g_main_context_iteration(context,false)){}std::this_thread::sleep_for(std::chrono::milliseconds(2));}
    }
    while(pendingCount)g_main_context_iteration(context,true);
    g_dbus_connection_unregister_object(bus,registration);g_dbus_node_info_unref(info);
    g_dbus_connection_close_sync(bus,nullptr,nullptr);g_object_unref(bus);
    g_main_context_pop_thread_default(context);g_main_context_unref(context);
  });
  int code=0;
  try {
    while(!ready)std::this_thread::sleep_for(std::chrono::milliseconds(2));
    if(serve || accessOnly){std::cout<<address<<std::endl;std::string line;std::getline(std::cin,line);}
    else {
      const auto file=temporary/"space # image.png";std::ofstream(file)<<"test image bytes";
      std::atomic_bool alive=true;
      require(setPortalWallpaper(file,"background",alive),"Wallpaper request failed");
      require(entered && received=="test image bytes" && application=="test.application" && previewSeen,"Descriptor, preview or application was lost");
      resultCode=1;require(!setPortalWallpaper(file,"background",alive),"Cancel reported success");
      auto fails=[&](auto task){bool failed=false;try{task();}catch(const std::exception&){failed=true;}require(failed,"Expected a failure");};
      resultCode=2;fails([&]{setPortalWallpaper(file,"background",alive);});resultCode=0;
      entered=false;require(setPortalWallpaper(file,"lockscreen",alive),"Lockscreen request failed");require(entered && receivedTarget=="lockscreen","Lockscreen target was lost");
      require(setPortalWallpaper(file,"both",alive),"Both request failed");require(receivedTarget=="both","Both target was lost");
      fails([&]{setPortalWallpaper(file,"invalid",alive);});
      fails([&]{setPortalWallpaper(temporary,"background",alive);});
      fails([&]{setPortalWallpaper(temporary/"missing","background",alive);});
      // A direct caller must not impersonate the trusted portal frontend.
      g_autoptr(GDBusConnection) client=g_bus_get_sync(G_BUS_TYPE_SESSION,nullptr,nullptr);
      GVariantBuilder options;g_variant_builder_init(&options,G_VARIANT_TYPE_VARDICT);
      g_autoptr(GError) error=nullptr;
      g_autoptr(GVariant) denied=g_dbus_connection_call_sync(client,name,object,"org.freedesktop.impl.portal.Wallpaper","SetWallpaperURI",
        g_variant_new("(osssa{sv})","/request","fake.app","","file:///tmp/test.png",&options),G_VARIANT_TYPE("(u)"),G_DBUS_CALL_FLAGS_NONE,1000,nullptr,&error);
      require(!denied && error,"Direct backend call was allowed");
      hold=true;entered=false;
      auto request=std::async(std::launch::async,[&]{return setPortalWallpaper(file,"background",alive);});
      while(!entered)std::this_thread::sleep_for(std::chrono::milliseconds(2));
      alive=false;require(request.wait_for(std::chrono::seconds(2))==std::future_status::ready,"Cancellation hung");
      require(!request.get() && closed,"Cancellation did not close the portal request");
      hold=false;
      std::cout<<"Wallpaper portal: FD transfer, alternate handles, response codes, targets, sender checks and cancellation passed\n";
    }
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';code=1;}
  running=false;server.get();g_test_dbus_down(testBus);g_object_unref(testBus);fs::remove_all(temporary);return code;
}
