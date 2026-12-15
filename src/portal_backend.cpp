#include "portal_backend.h"
#include <stdexcept>

namespace ballpaper {
namespace {
constexpr auto xml=R"(<node>
  <interface name="org.freedesktop.impl.portal.Wallpaper">
    <method name="SetWallpaperURI">
      <arg type="o" direction="in"/><arg type="s" direction="in"/>
      <arg type="s" direction="in"/><arg type="s" direction="in"/>
      <arg type="a{sv}" direction="in"/><arg type="u" direction="out"/>
    </method>
    <property name="version" type="u" access="read"/>
  </interface>
  <interface name="org.freedesktop.impl.portal.Request">
    <method name="Close"/><signal name="Created"/>
    <property name="version" type="u" access="read"/>
  </interface>
</node>)";
bool isFrontend(GDBusConnection* bus,const char* sender) {
  g_autoptr(GVariant) owner=g_dbus_connection_call_sync(bus,"org.freedesktop.DBus","/org/freedesktop/DBus",
    "org.freedesktop.DBus","GetNameOwner",g_variant_new("(s)","org.freedesktop.portal.Desktop"),
    G_VARIANT_TYPE("(s)"),G_DBUS_CALL_FLAGS_NONE,1000,nullptr,nullptr);
  if(!owner)return false;
  const char* name;g_variant_get(owner,"(&s)",&name);return std::string(sender)==name;
}
GVariant* version(GDBusConnection*,const gchar*,const gchar*,const gchar* interface,const gchar*,GError**,gpointer) {
  return g_variant_new_uint32(std::string(interface)=="org.freedesktop.impl.portal.Request"?2:1);
}
}
struct WallpaperPortalBackend::Impl {
  GDBusConnection* bus;
  GDBusNodeInfo* info;
  guint registration=0;
  Apply apply;
  GMainContext* context=g_main_context_ref_thread_default();
  struct Job {
    Impl* owner;
    GDBusMethodInvocation* invocation;
    std::string sender,uri,app,target;
    bool preview;
    guint registration=0,watch=0;
    std::atomic_bool alive=true;
  };
  std::unique_ptr<Job> job;
  static void close(GDBusConnection*,const gchar* sender,const gchar*,const gchar*,const gchar*,
                    GVariant*,GDBusMethodInvocation* invocation,gpointer data) {
    auto& job=*static_cast<Job*>(data);
    if(job.sender!=sender){g_dbus_method_invocation_return_dbus_error(invocation,"org.freedesktop.DBus.Error.AccessDenied","Only the requesting portal may close this request");return;}
    job.alive=false;g_dbus_method_invocation_return_value(invocation,nullptr);
  }
  static void vanished(GDBusConnection*,const gchar*,gpointer data){static_cast<Job*>(data)->alive=false;}
  static void work(GTask* task,gpointer,gpointer data,GCancellable*) {
    auto& job=*static_cast<Job*>(data);
    unsigned result=2;
    try{if(job.alive)result=job.owner->apply(job.uri,job.app,job.target,job.preview,job.alive);}
    catch(const std::exception& e){g_printerr("ballpaper-portal: %s\n",e.what());}
    g_task_return_int(task,job.alive?result:1);
  }
  static void finished(GObject*,GAsyncResult* result,gpointer data) {
    auto& self=*static_cast<Impl*>(data);
    auto& job=*self.job;
    const auto code=g_task_propagate_int(G_TASK(result),nullptr);
    g_bus_unwatch_name(job.watch);
    g_dbus_connection_unregister_object(self.bus,job.registration);
    g_dbus_method_invocation_return_value(job.invocation,g_variant_new("(u)",static_cast<unsigned>(code)));
    g_object_unref(job.invocation);self.job.reset();
  }
  static void method(GDBusConnection* bus,const gchar* sender,const gchar*,const gchar*,const gchar*,
                     GVariant* args,GDBusMethodInvocation* invocation,gpointer data) {
    auto& self=*static_cast<Impl*>(data);
    if(!isFrontend(bus,sender)){g_dbus_method_invocation_return_dbus_error(invocation,"org.freedesktop.DBus.Error.AccessDenied","Wallpaper requests must come through xdg-desktop-portal");return;}
    const char *handle,*app,*parent,*uri;
    g_autoptr(GVariant) options=nullptr;
    g_variant_get(args,"(&o&s&s&s@a{sv})",&handle,&app,&parent,&uri,&options);
    (void)parent; // Standalone native confirmation; no foreign parent import yet.
    const char* target="background";gboolean preview=false;
    g_autoptr(GVariant) setOn=g_variant_lookup_value(options,"set-on",nullptr);
    g_autoptr(GVariant) show=g_variant_lookup_value(options,"show-preview",nullptr);
    if(self.job || (setOn && !g_variant_is_of_type(setOn,G_VARIANT_TYPE_STRING)) ||
       (show && !g_variant_is_of_type(show,G_VARIANT_TYPE_BOOLEAN))) {
      g_dbus_method_invocation_return_value(invocation,g_variant_new("(u)",2u));return;
    }
    g_variant_lookup(options,"set-on","&s",&target);g_variant_lookup(options,"show-preview","b",&preview);
    if(std::string(target)!="background" && std::string(target)!="lockscreen" && std::string(target)!="both") {g_dbus_method_invocation_return_value(invocation,g_variant_new("(u)",2u));return;}
    auto job=std::make_unique<Job>();job->owner=&self;job->sender=sender;job->uri=uri;job->app=app;job->target=target;job->preview=preview;
    static const GDBusInterfaceVTable requests{close,version,nullptr,{}};
    job->registration=g_dbus_connection_register_object(bus,handle,self.info->interfaces[1],&requests,job.get(),nullptr,nullptr);
    if(!job->registration){g_dbus_method_invocation_return_value(invocation,g_variant_new("(u)",2u));return;}
    job->invocation=G_DBUS_METHOD_INVOCATION(g_object_ref(invocation));
    job->watch=g_bus_watch_name_on_connection(bus,sender,G_BUS_NAME_WATCHER_FLAGS_NONE,nullptr,vanished,job.get(),nullptr);
    self.job=std::move(job);
    g_dbus_connection_emit_signal(bus,sender,handle,"org.freedesktop.impl.portal.Request","Created",nullptr,nullptr);
    g_autoptr(GTask) task=g_task_new(nullptr,nullptr,finished,&self);
    g_task_set_task_data(task,self.job.get(),nullptr);g_task_run_in_thread(task,work);
  }
  Impl(GDBusConnection* connection,Apply handler):bus(G_DBUS_CONNECTION(g_object_ref(connection))),info(g_dbus_node_info_new_for_xml(xml,nullptr)),apply(std::move(handler)) {
    static const GDBusInterfaceVTable table{method,version,nullptr,{}};
    g_autoptr(GError) error=nullptr;
    registration=g_dbus_connection_register_object(bus,"/org/freedesktop/portal/desktop",info->interfaces[0],&table,this,nullptr,&error);
    if(!registration){g_main_context_unref(context);g_dbus_node_info_unref(info);g_object_unref(bus);throw std::runtime_error(error->message);}
  }
  ~Impl() {
    g_dbus_connection_unregister_object(bus,registration);
    if(job)job->alive=false;
    while(job)g_main_context_iteration(context,true);
    g_main_context_unref(context);
    g_dbus_node_info_unref(info);g_object_unref(bus);
  }
};
WallpaperPortalBackend::WallpaperPortalBackend(GDBusConnection* bus,Apply apply):impl(std::make_unique<Impl>(bus,std::move(apply))){}
WallpaperPortalBackend::~WallpaperPortalBackend()=default;
}
