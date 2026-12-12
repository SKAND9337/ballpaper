#include "workspaces.h"
#include "process.h"
#include <cstring>
#include <cstdlib>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace ballpaper {
Json niriWorkspaceEvent(Json rows,const Json& event,const std::string& session) {
  if(event.contains("WorkspacesChanged")) {
    const auto& source=event.at("WorkspacesChanged").at("workspaces");
    if(!source.is_array() || source.size()>1024)throw std::runtime_error("Invalid Niri workspace snapshot");
    rows=Json::array();
    for(const auto& workspace:source) {
      const auto name=workspace.value("name",Json());
      rows.push_back({{"id","ws-niri-"+std::to_string(workspace.at("id").get<std::uint64_t>())},
        {"name",name.is_string()?name.get<std::string>():""},{"named",name.is_string() && !name.get<std::string>().empty()},
        {"index",workspace.at("idx")},{"output",workspace.at("output")},{"active",workspace.at("is_active")},
        {"focused",workspace.at("is_focused")},{"session",session}});
    }
  }else if(event.contains("WorkspaceActivated")) {
    const auto& activated=event.at("WorkspaceActivated");const auto id="ws-niri-"+std::to_string(activated.at("id").get<std::uint64_t>());
    const auto found=std::find_if(rows.begin(),rows.end(),[&](const auto& row){return row.at("id")==id;});
    if(found==rows.end())return rows;
    const auto output=found->at("output");const bool focused=activated.at("focused");
    for(auto& row:rows){if(row.at("output")==output)row["active"]=row.at("id")==id;if(focused)row["focused"]=row.at("id")==id;}
  }
  return rows;
}
Json hyprlandWorkspaceSnapshot(const Json& workspaces,const Json& monitors,const std::string& session) {
  if(!workspaces.is_array() || !monitors.is_array() || workspaces.size()>1024 || monitors.size()>64)throw std::runtime_error("Invalid Hyprland workspace snapshot");
  Json rows=Json::array();
  for(const auto& workspace:workspaces) {
    const auto name=workspace.at("name").get<std::string>();
    const auto address=workspace.value("address",std::string{});
    // Recent Hyprland versions use addresses and omit numeric IDs for named workspaces.
    // Older versions assign negative IDs to both named and special workspaces.
    if(name=="special" || name.starts_with("special:") || address.starts_with("special:") || workspace.value("type","")=="special")continue;
    const auto id=workspace.value("id",0);
    const auto output=workspace.at("monitor").get<std::string>();bool active=false,focused=false;
    for(const auto& monitor:monitors)if(monitor.at("name")==output) {
      const auto& current=monitor.at("activeWorkspace");
      active=!address.empty()?current.value("address","")==address:(current.contains("id") && current["id"]==id);
      focused=active && monitor.value("focused",false);
    }
    rows.push_back({{"id","ws-hyprland-"+(address.empty()?std::to_string(id):address)},{"name",name},{"named",true},{"index",id},{"output",output},{"active",active},{"focused",focused},{"session",session},{"window_count",workspace.value("windows",0)}});
  }
  return rows;
}
Workspaces::Workspaces() {
  if(const char* value=std::getenv("UMBRIEL_SOCKET");value && *value)path=value;
  else if(const char* value=std::getenv("NIRI_SOCKET");value && *value){path=value;provider="Niri";}
  else if(const char* value=std::getenv("HYPRLAND_INSTANCE_SIGNATURE");value && *value) {
    if(const char* runtime=std::getenv("XDG_RUNTIME_DIR");runtime && *runtime){path=(fs::path(runtime)/"hypr"/value/".socket2.sock").string();provider="Hyprland";}
  }
  else {
    const char* runtime=std::getenv("XDG_RUNTIME_DIR"),*display=std::getenv("WAYLAND_DISPLAY");
    if(runtime && display)path=(fs::path(runtime)/("umbriel-"+std::string(display)+".sock")).string();
  }
  if(path.empty())error="No supported compositor workspace connection is configured.";
}
Workspaces::~Workspaces(){alive=false;if(fd>=0)close(fd);}
void Workspaces::disconnect(const std::string& message) {
  if(fd>=0)close(fd);
  fd=-1;connected=false;input.clear();output.clear();sent=0;++generation;
  error=message;retry=std::chrono::steady_clock::now()+std::chrono::seconds(2);
}
void Workspaces::tick() {
  const auto now=std::chrono::steady_clock::now();
  if(provider=="Hyprland" && snapshot.valid() && snapshot.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
    try {const auto result=snapshot.get();if(result.at("generation")==generation && fd>=0){rows=result.at("rows");connected=true;error.clear();}}
    catch(const std::exception& e){disconnect(e.what());}
  }
  if(provider=="Hyprland" && fd>=0 && refreshNeeded && !snapshot.valid()) {
    refreshNeeded=false;const auto token=generation;const auto currentSession=session;
    snapshot=std::async(std::launch::async,[this,token,currentSession]{
      const auto workspaces=runTool({"hyprctl","-j","workspaces"},std::chrono::seconds(3),&alive);
      const auto monitors=runTool({"hyprctl","-j","monitors"},std::chrono::seconds(3),&alive);
      if(workspaces.code || monitors.code)throw std::runtime_error("Could not read Hyprland workspaces with hyprctl");
      return Json{{"generation",token},{"rows",hyprlandWorkspaceSnapshot(Json::parse(workspaces.output),Json::parse(monitors.output),currentSession)}};
    });
  }
  if(fd>=0){if(!connected && now>deadline)disconnect(provider+" workspace subscription timed out");return;}
  if(path.empty() || now<retry)return;
  sockaddr_un addr{};addr.sun_family=AF_UNIX;
  if(path.size()>=sizeof(addr.sun_path)){error=provider+" socket path is too long";return;}
  std::memcpy(addr.sun_path,path.c_str(),path.size()+1);
  fd=socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC|SOCK_NONBLOCK,0);
  if(fd<0 || (connect(fd,reinterpret_cast<sockaddr*>(&addr),sizeof(addr))<0 && errno!=EINPROGRESS)) {
    disconnect("Cannot connect to "+provider+" workspace events");return;
  }
  struct stat info{};
  if(stat(path.c_str(),&info)==0)session=std::to_string(info.st_dev)+":"+std::to_string(info.st_ino)+":"+std::to_string(info.st_ctim.tv_sec)+":"+std::to_string(info.st_ctim.tv_nsec);
  output=provider=="Niri"?"\"EventStream\"\n":provider=="Hyprland"?"":"{\"cmd\":\"subscribe\",\"events\":[\"workspaces\"]}\n";sent=0;
  refreshNeeded=provider=="Hyprland";deadline=now+std::chrono::seconds(8);
}
std::size_t Workspaces::addFds(std::vector<pollfd>& fds) {
  const auto index=fds.size();fds.push_back({fd,static_cast<short>(POLLIN|(sent<output.size()?POLLOUT:0)),0});return index;
}
void Workspaces::dispatch(const std::vector<pollfd>& fds,std::size_t index) {
  if(fd<0 || index>=fds.size() || fds[index].fd!=fd)return;
  const auto events=fds[index].revents;
  if(events&(POLLERR|POLLNVAL)){disconnect(provider+" workspace connection failed");return;}
  if(events&POLLOUT) {
    const auto n=send(fd,output.data()+sent,output.size()-sent,MSG_NOSIGNAL);
    if(n>0)sent+=n;
    else if(n<0 && errno!=EAGAIN && errno!=EINTR){disconnect("Cannot subscribe to "+provider+" workspaces");return;}
  }
  if(events&POLLIN) {
    char data[8192];const auto n=recv(fd,data,sizeof(data),0);
    if(n==0){disconnect(provider+" workspace connection closed");return;}
    if(n<0){if(errno!=EAGAIN && errno!=EINTR)disconnect("Cannot read "+provider+" workspace events");return;}
    input.append(data,n);
    if(input.size()>1024*1024){disconnect(provider+" workspace snapshot is too large");return;}
    try {
      for(auto end=input.find('\n');end!=std::string::npos;end=input.find('\n')) {
        const auto line=input.substr(0,end);input.erase(0,end+1);
        if(provider=="Hyprland") {
          const auto kind=line.substr(0,line.find(">>"));
          if(kind.starts_with("workspace") || kind.starts_with("focusedmon") || kind.starts_with("createworkspace") || kind.starts_with("destroyworkspace") || kind.starts_with("moveworkspace") || kind.starts_with("renameworkspace") || kind.starts_with("monitor"))refreshNeeded=true;
          continue;
        }
        const auto event=Json::parse(line);
        if(provider=="Niri") {
          if(event.contains("Err"))throw std::runtime_error(event.at("Err").get<std::string>());
          rows=niriWorkspaceEvent(rows,event,session);if(event.contains("WorkspacesChanged")){connected=true;error.clear();}continue;
        }
        if(event.contains("err"))throw std::runtime_error(event.at("err").get<std::string>());
        if(event.value("event","")=="workspaces") {
          const auto& data=event.at("data");if(!data.is_array())throw std::runtime_error("Invalid workspace snapshot");
          for(const auto& row:data) {
            row.at("id").get<std::string>();row.at("active").get<bool>();
            if(!row.at("output").is_null())row.at("output").get<std::string>();
          }
          rows=data;for(auto& row:rows)row["session"]=session;connected=true;error.clear();
        }
      }
    }catch(const std::exception& e){disconnect(e.what());return;}
  }
  if(events&POLLHUP)disconnect(provider+" workspace connection closed");
}
}
