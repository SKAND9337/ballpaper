#include "greeter_publish.h"
#include <array>
#include <vector>
#include <stdexcept>
#include <cstring>
#include <cstdint>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <unistd.h>

namespace ballpaper {
namespace {
struct Fd {int value;~Fd(){if(value>=0)close(value);}};
void require(bool okay,const char* message){if(!okay)throw std::runtime_error(message);}
uint32_t big(const unsigned char* p){return uint32_t(p[0])<<24|uint32_t(p[1])<<16|uint32_t(p[2])<<8|p[3];}
void validatePng(const std::vector<unsigned char>& data) {
  const unsigned char signature[]{137,80,78,71,13,10,26,10};
  require(data.size()>=45 && !memcmp(data.data(),signature,8),"Expected a PNG image");
  require(big(data.data()+8)==13 && !memcmp(data.data()+12,"IHDR",4),"Invalid PNG header");
  const auto width=big(data.data()+16),height=big(data.data()+20);
  require(width && height && width<=16384 && height<=16384 && uint64_t(width)*height<=64000000,"PNG dimensions exceed the login background limit");
  bool pixels=false,ended=false;
  for(size_t offset=8;offset<data.size();) {
    require(data.size()-offset>=12,"Truncated PNG chunk");
    const auto length=big(data.data()+offset);
    require(length<=data.size()-offset-12,"Truncated PNG data");
    const auto* type=data.data()+offset+4;
    if(!memcmp(type,"IDAT",4))pixels=true;
    if(!memcmp(type,"IEND",4)){require(length==0 && offset+12==data.size(),"Invalid PNG ending");ended=true;}
    offset+=size_t(length)+12;
  }
  require(pixels && ended,"Incomplete PNG image");
}
}
void publishGreeterPng(const std::filesystem::path& source,const std::filesystem::path& directory,uid_t sourceOwner) {
  Fd input{open(source.c_str(),O_RDONLY|O_CLOEXEC|O_NONBLOCK|O_NOFOLLOW)};
  require(input.value>=0,"Cannot open background image (symlinks are not accepted)");
  struct stat info{};
  require(!fstat(input.value,&info) && S_ISREG(info.st_mode) && info.st_uid==sourceOwner,
          "Background must be a regular file owned by the requesting user");
  require(info.st_size>0 && info.st_size<=128*1024*1024,"Background must be at most 128 MiB");
  std::vector<unsigned char> data(static_cast<size_t>(info.st_size));
  for(size_t at=0;at<data.size();) {
    const auto n=read(input.value,data.data()+at,data.size()-at);
    if(n<0 && errno==EINTR)continue;
    require(n>0,"Cannot read complete background image");at+=n;
  }
  validatePng(data);
  // Never follow a user-controlled destination directory or file. In production
  // this is /var/lib/ballpaper and the process owner is root.
  Fd parent{open(directory.parent_path().c_str(),O_DIRECTORY|O_RDONLY|O_CLOEXEC|O_NOFOLLOW)};
  require(parent.value>=0 && !fstat(parent.value,&info) && info.st_uid==geteuid() && !(info.st_mode&0022),"Unsafe background parent directory");
  const auto name=directory.filename().string();
  require(!mkdirat(parent.value,name.c_str(),0755) || errno==EEXIST,"Cannot create background directory");
  Fd dest{openat(parent.value,name.c_str(),O_DIRECTORY|O_RDONLY|O_CLOEXEC|O_NOFOLLOW)};
  require(dest.value>=0 && !fstat(dest.value,&info) && info.st_uid==geteuid() && !(info.st_mode&0022),"Unsafe background destination directory");
  Fd lock{openat(dest.value,".publish.lock",O_CREAT|O_RDWR|O_CLOEXEC|O_NOFOLLOW,0600)};
  require(lock.value>=0 && !flock(lock.value,LOCK_EX|LOCK_NB),"Another login background update is running");
  if(!fstatat(dest.value,"greeter.png",&info,AT_SYMLINK_NOFOLLOW))
    require(S_ISREG(info.st_mode) && info.st_uid==geteuid(),"Unsafe existing login background");
  else require(errno==ENOENT,"Cannot inspect existing login background");
  const auto temporary=".greeter-"+std::to_string(getpid())+".png";
  Fd output{openat(dest.value,temporary.c_str(),O_CREAT|O_EXCL|O_WRONLY|O_CLOEXEC|O_NOFOLLOW,0600)};
  require(output.value>=0,"Cannot stage login background");
  struct Cleanup {int dir;std::string name;~Cleanup(){unlinkat(dir,name.c_str(),0);}} cleanup{dest.value,temporary};
  for(size_t at=0;at<data.size();) {
    const auto n=write(output.value,data.data()+at,data.size()-at);
    if(n<0 && errno==EINTR)continue;
    require(n>0,"Cannot write login background");at+=n;
  }
  require(!fchmod(output.value,0644) && !fsync(output.value),"Cannot finish login background");
  require(!renameat(dest.value,temporary.c_str(),dest.value,"greeter.png"),"Cannot publish login background");
  require(!fsync(dest.value),"Cannot persist login background");
}
}
