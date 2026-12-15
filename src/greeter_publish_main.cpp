#include "greeter_publish.h"
#include <charconv>
#include <iostream>
#include <string_view>
#include <unistd.h>
int main(int argc,char** argv) {
  if(argc==2 && std::string_view(argv[1])=="--help") {
    std::cout<<"Usage: ballpaper-greeter-publish --setup | --publish IMAGE.png\n--setup grants the invoking user a dedicated public background directory.\n--publish performs a legacy one-off publication.\n";return 0;
  }
  try {
    const bool setup=argc==2 && std::string_view(argv[1])=="--setup";
    if(!setup && (argc!=3 || std::string_view(argv[1])!="--publish"))throw std::runtime_error("Expected --setup or --publish IMAGE.png");
    if(geteuid()!=0)throw std::runtime_error("Administrator authorization is required");
    const char* text=getenv("SUDO_UID");
    if(!text || !*text)text=getenv("PKEXEC_UID");
    if(!text || !*text)throw std::runtime_error("Run this helper through sudo or pkexec");
    uid_t uid;const std::string_view value(text);
    const auto parsed=std::from_chars(value.data(),value.data()+value.size(),uid);
    if(parsed.ec!=std::errc{} || parsed.ptr!=value.data()+value.size() || uid==0)
      throw std::runtime_error("Invalid requesting user");
    if(setup) {
      ballpaper::setupGreeterDirectory("/var/lib/ballpaper",uid);
      std::cout<<"Background updates enabled for user "<<uid<<". Configure the greeter to read /var/lib/ballpaper/user-"<<uid<<"/greeter.png, then select an image in Ballpaper.\n";return 0;
    }
    ballpaper::publishGreeterPng(argv[2],"/var/lib/ballpaper",uid);
    std::cout<<"/var/lib/ballpaper/greeter.png\n";return 0;
  }catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
