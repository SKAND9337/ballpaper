// A private, read-only AccountsService fixture for ReGreet's demo mode.
#include <gio/gio.h>
#include <atomic>
#include <iostream>
#include <thread>
#include <chrono>
#include <string>
int main() {
  auto* test=g_test_dbus_new(G_TEST_DBUS_NONE);g_test_dbus_up(test);
  const auto* address=g_test_dbus_get_bus_address(test);
  auto* bus=g_dbus_connection_new_for_address_sync(address,GDBusConnectionFlags(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT|G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),nullptr,nullptr,nullptr);
  if(!bus)return 1;
  auto* owned=g_dbus_connection_call_sync(bus,"org.freedesktop.DBus","/org/freedesktop/DBus","org.freedesktop.DBus","RequestName",g_variant_new("(su)","org.freedesktop.Accounts",0),G_VARIANT_TYPE("(u)"),G_DBUS_CALL_FLAGS_NONE,1000,nullptr,nullptr);
  if(!owned)return 1;
  g_variant_unref(owned);
  auto* info=g_dbus_node_info_new_for_xml(R"(<node>
    <interface name="org.freedesktop.Accounts"><method name="ListCachedUsers"><arg type="ao" direction="out"/></method></interface>
    <interface name="org.freedesktop.Accounts.User"><property name="UserName" type="s" access="read"/><property name="RealName" type="s" access="read"/><property name="Shell" type="s" access="read"/></interface>
  </node>)",nullptr);
  static const GDBusInterfaceVTable accounts{+[](GDBusConnection*,const gchar*,const gchar*,const gchar*,const gchar*,GVariant*,GDBusMethodInvocation* call,gpointer){
    GVariantBuilder users;g_variant_builder_init(&users,G_VARIANT_TYPE("ao"));g_variant_builder_add(&users,"o","/org/freedesktop/Accounts/User1000");
    g_dbus_method_invocation_return_value(call,g_variant_new("(ao)",&users));
  },nullptr,nullptr,{}};
  static const GDBusInterfaceVTable user{nullptr,+[](GDBusConnection*,const gchar*,const gchar*,const gchar*,const gchar* property,GError**,gpointer)->GVariant*{
    const std::string name=property;
    return g_variant_new_string(name=="UserName"?"background-test":name=="RealName"?"Background test":"/bin/false");
  },nullptr,{}};
  const auto first=g_dbus_connection_register_object(bus,"/org/freedesktop/Accounts",info->interfaces[0],&accounts,nullptr,nullptr,nullptr);
  const auto second=g_dbus_connection_register_object(bus,"/org/freedesktop/Accounts/User1000",info->interfaces[1],&user,nullptr,nullptr,nullptr);
  std::atomic_bool running=true;std::thread input([&]{std::string line;std::getline(std::cin,line);running=false;});
  std::cout<<address<<std::endl;
  while(running){while(g_main_context_iteration(nullptr,false)){}std::this_thread::sleep_for(std::chrono::milliseconds(2));}
  input.join();g_dbus_connection_unregister_object(bus,first);g_dbus_connection_unregister_object(bus,second);
  g_dbus_node_info_unref(info);g_dbus_connection_close_sync(bus,nullptr,nullptr);g_object_unref(bus);
  g_test_dbus_down(test);g_object_unref(test);return 0;
}
