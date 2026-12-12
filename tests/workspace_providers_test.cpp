#include "workspaces.h"
#include "buckets.h"
#include <iostream>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <thread>
#include <cstring>
using namespace ballpaper;
void check(bool v,const char* text){if(!v)throw std::runtime_error(text);}
int main() {
  char pattern[]="/tmp/ballpaper-workspace-providers-XXXXXX";const fs::path root=mkdtemp(pattern);int listener=-1,client=-1;
  try {
    const Json initial{{"WorkspacesChanged",{{"workspaces",Json::array({
      {{"id",1},{"idx",1},{"name",nullptr},{"output","DP-1"},{"is_active",true},{"is_focused",true}},
      {{"id",2},{"idx",2},{"name","work"},{"output","DP-1"},{"is_active",false},{"is_focused",false}},
      {{"id",3},{"idx",1},{"name",nullptr},{"output","DP-2"},{"is_active",true},{"is_focused",false}}
    })}}}};
    auto rows=niriWorkspaceEvent(Json::array(),initial,"session");check(rows.size()==3 && rows[1]["named"] && !rows[0]["named"].get<bool>(),"Niri names incorrect");
    const auto key=workspaceIdentity(rows[0]);check(!key.empty(),"Niri unnamed workspace lost stable identity");
    rows=niriWorkspaceEvent(rows,{{"WorkspaceActivated",{{"id",2},{"focused",true}}}},"session");
    check(!rows[0]["active"].get<bool>() && rows[1]["active"] && rows[1]["focused"] && rows[2]["active"],"Niri activation changed another output");
    auto moved=initial;moved["WorkspacesChanged"]["workspaces"][0]["output"]="DP-2";
    rows=niriWorkspaceEvent(rows,moved,"session");check(workspaceIdentity(rows[0])==key,"Niri output move changed identity");
    const auto hypr=hyprlandWorkspaceSnapshot(Json::array({{{"id",1},{"name","1"},{"monitor","DP-1"}},{{"id",2},{"name","code"},{"monitor","DP-1"}},{{"id",-99},{"name","special:scratch"},{"monitor","DP-1"}}}),Json::array({{{"name","DP-1"},{"focused",true},{"activeWorkspace",{{"id",2}}}}}),"hypr-session");
    check(hypr.size()==2 && hypr[1]["active"] && hypr[1]["focused"] && !hypr[0]["active"].get<bool>(),"Hyprland active workspace / special filtering failed");
    const auto named=hyprlandWorkspaceSnapshot(Json::array({{{"id",-1337},{"name","code"},{"monitor","DP-1"}}}),Json::array({{{"name","DP-1"},{"focused",true},{"activeWorkspace",{{"id",-1337}}}}}),"session");
    check(named.size()==1 && named[0]["active"],"Negative named Hyprland workspace was omitted");
    const auto addressed=hyprlandWorkspaceSnapshot(Json::array({{{"address","name:code"},{"type","named"},{"name","code"},{"monitor","DP-1"}}}),Json::array({{{"name","DP-1"},{"focused",true},{"activeWorkspace",{{"address","name:code"}}}}}),"session");
    check(addressed.size()==1 && addressed[0]["focused"],"Addressed Hyprland workspace was omitted");
    // Exercise real framing and nonblocking subscription against a disposable socket.
    const auto path=(root/"niri.sock").string();unsetenv("UMBRIEL_SOCKET");unsetenv("HYPRLAND_INSTANCE_SIGNATURE");setenv("NIRI_SOCKET",path.c_str(),1);
    listener=socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0);sockaddr_un addr{};addr.sun_family=AF_UNIX;std::strcpy(addr.sun_path,path.c_str());
    check(bind(listener,reinterpret_cast<sockaddr*>(&addr),sizeof(addr))==0 && listen(listener,1)==0,"Cannot create fake compositor");
    Workspaces subscription;check(subscription.provider=="Niri","Niri provider not selected");subscription.tick();client=accept4(listener,nullptr,nullptr,SOCK_CLOEXEC);
    auto dispatch=[&]{std::vector<pollfd> fds;const auto index=subscription.addFds(fds);poll(fds.data(),fds.size(),100);subscription.dispatch(fds,index);};
    dispatch();char data[64]{};const auto count=read(client,data,sizeof(data));check(std::string(data,count)=="\"EventStream\"\n","Wrong Niri subscription");
    const auto reply=std::string("{\"Ok\":\"Handled\"}\n")+initial.dump()+"\n";
    check(write(client,reply.data(),15)==15,"Fake event write failed");dispatch();check(!subscription.connected,"Partial event was accepted");
    check(write(client,reply.data()+15,reply.size()-15)==static_cast<ssize_t>(reply.size()-15),"Fake snapshot write failed");dispatch();
    check(subscription.connected && subscription.rows.size()==3,"Niri snapshot was not consumed");
    close(client);client=-1;dispatch();check(!subscription.connected && subscription.rows.size()==3,"Disconnect discarded last known workspaces");
    close(listener);listener=-1;fs::remove_all(root);std::cout<<"Workspace provider checks passed\n";return 0;
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';if(client>=0)close(client);if(listener>=0)close(listener);fs::remove_all(root);return 1;}
}
