#include "workspaces.h"
#include <cstring>
#include <cstdlib>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace ballpaper {
Workspaces::Workspaces() {
  if(const char* value=std::getenv("UMBRIEL_SOCKET");value && *value)path=value;
  else {
    const char* runtime=std::getenv("XDG_RUNTIME_DIR"),*display=std::getenv("WAYLAND_DISPLAY");
    if(runtime && display)path=(fs::path(runtime)/("umbriel-"+std::string(display)+".sock")).string();
  }
  if(path.empty())error="No Umbriel connection is configured for this session.";
}
Workspaces::~Workspaces(){if(fd>=0)close(fd);}
void Workspaces::disconnect(const std::string& message) {
  if(fd>=0)close(fd);
  fd=-1;connected=false;input.clear();output.clear();sent=0;
  error=message;retry=std::chrono::steady_clock::now()+std::chrono::seconds(2);
}
void Workspaces::tick() {
  const auto now=std::chrono::steady_clock::now();
  if(fd>=0){if(!connected && now>deadline)disconnect("Umbriel workspace subscription timed out");return;}
  if(path.empty() || now<retry)return;
  sockaddr_un addr{};addr.sun_family=AF_UNIX;
  if(path.size()>=sizeof(addr.sun_path)){error="Umbriel socket path is too long";return;}
  std::memcpy(addr.sun_path,path.c_str(),path.size()+1);
  fd=socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC|SOCK_NONBLOCK,0);
  if(fd<0 || (connect(fd,reinterpret_cast<sockaddr*>(&addr),sizeof(addr))<0 && errno!=EINPROGRESS)) {
    disconnect("Cannot connect to Umbriel workspace events");return;
  }
  struct stat info{};
  if(stat(path.c_str(),&info)==0)session=std::to_string(info.st_dev)+":"+std::to_string(info.st_ino)+":"+std::to_string(info.st_ctim.tv_sec)+":"+std::to_string(info.st_ctim.tv_nsec);
  output="{\"cmd\":\"subscribe\",\"events\":[\"workspaces\"]}\n";sent=0;
  deadline=now+std::chrono::seconds(5);
}
std::size_t Workspaces::addFds(std::vector<pollfd>& fds) {
  const auto index=fds.size();fds.push_back({fd,static_cast<short>(POLLIN|(sent<output.size()?POLLOUT:0)),0});return index;
}
void Workspaces::dispatch(const std::vector<pollfd>& fds,std::size_t index) {
  if(fd<0 || index>=fds.size() || fds[index].fd!=fd)return;
  const auto events=fds[index].revents;
  if(events&(POLLERR|POLLNVAL)){disconnect("Umbriel workspace connection failed");return;}
  if(events&POLLOUT) {
    const auto n=send(fd,output.data()+sent,output.size()-sent,MSG_NOSIGNAL);
    if(n>0)sent+=n;
    else if(n<0 && errno!=EAGAIN && errno!=EINTR){disconnect("Cannot subscribe to Umbriel workspaces");return;}
  }
  if(events&POLLIN) {
    char data[8192];const auto n=recv(fd,data,sizeof(data),0);
    if(n==0){disconnect("Umbriel workspace connection closed");return;}
    if(n<0){if(errno!=EAGAIN && errno!=EINTR)disconnect("Cannot read Umbriel workspace events");return;}
    input.append(data,n);
    if(input.size()>1024*1024){disconnect("Umbriel workspace snapshot is too large");return;}
    try {
      for(auto end=input.find('\n');end!=std::string::npos;end=input.find('\n')) {
        const auto event=Json::parse(input.substr(0,end));input.erase(0,end+1);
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
  if(events&POLLHUP)disconnect("Umbriel workspace connection closed");
}
}
