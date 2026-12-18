#include "xmp_keywords.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <set>

namespace ballpaper {
namespace {
constexpr std::uint32_t maxPacket=1024*1024;
std::string decodeEntities(const std::string& text) {
  std::string out;out.reserve(text.size());
  for(std::size_t i=0;i<text.size();++i) {
    if(text[i]!='&'){out+=text[i];continue;}
    const auto end=text.find(';',i);if(end==std::string::npos || end-i>10){out+=text[i];continue;}
    const auto name=text.substr(i+1,end-i-1);unsigned long code=0;
    if(name=="amp")out+='&';else if(name=="lt")out+='<';else if(name=="gt")out+='>';
    else if(name=="quot")out+='"';else if(name=="apos")out+='\'';
    else if(name.size()>1 && name[0]=='#') {
      try{code=name[1]=='x' || name[1]=='X'?std::stoul(name.substr(2),nullptr,16):std::stoul(name.substr(1));}catch(...){out+=text.substr(i,end-i+1);i=end;continue;}
      if(code<0x80)out+=char(code);
      else if(code<0x800){out+=char(0xc0|(code>>6));out+=char(0x80|(code&63));}
      else if(code<0x10000){out+=char(0xe0|(code>>12));out+=char(0x80|((code>>6)&63));out+=char(0x80|(code&63));}
      else if(code<0x110000){out+=char(0xf0|(code>>18));out+=char(0x80|((code>>12)&63));out+=char(0x80|((code>>6)&63));out+=char(0x80|(code&63));}
    }else{out+=text.substr(i,end-i+1);}
    i=end;
  }
  return out;
}
std::string trim(std::string text) {
  const auto space=[](unsigned char c){return std::isspace(c);};
  text.erase(text.begin(),std::find_if_not(text.begin(),text.end(),space));
  text.erase(std::find_if_not(text.rbegin(),text.rend(),space).base(),text.end());
  return text;
}
// Values of rdf:li inside one property element; the list element itself (Bag/Seq) does not matter.
std::vector<std::string> listItems(const std::string& packet,const std::string& property) {
  std::vector<std::string> values;
  for(auto open=packet.find("<"+property);open!=std::string::npos;open=packet.find("<"+property,open+1)) {
    const auto after=packet[open+property.size()+1];if(after!='>' && after!=' ' && after!='\t' && after!='\n' && after!='\r')continue;
    const auto close=packet.find("</"+property+">",open);if(close==std::string::npos)break;
    for(auto li=packet.find("<rdf:li",open);li!=std::string::npos && li<close;li=packet.find("<rdf:li",li+1)) {
      const auto start=packet.find('>',li);if(start==std::string::npos || start>close)break;
      if(packet[start-1]=='/')continue;
      const auto end=packet.find("</rdf:li>",start);if(end==std::string::npos || end>close)break;
      values.push_back(trim(decodeEntities(packet.substr(start+1,end-start-1))));
    }
  }
  return values;
}
std::uint32_t little(const std::uint8_t* b){return b[0]|(b[1]<<8)|(b[2]<<16)|(std::uint32_t(b[3])<<24);}
std::uint32_t big(const std::uint8_t* b){return (std::uint32_t(b[0])<<24)|(b[1]<<16)|(b[2]<<8)|b[3];}
std::string readBytes(std::ifstream& file,std::uint32_t size) {
  if(size>maxPacket)return {};
  std::string data(size,'\0');
  return file.read(data.data(),size)?data:std::string{};
}
// Chunk walks seek past pixel data, so reading metadata costs a few small reads per file.
std::string webpPacket(std::ifstream& file) {
  std::array<std::uint8_t,8> header{};
  while(file.read(reinterpret_cast<char*>(header.data()),8)) {
    const auto size=little(header.data()+4);
    if(std::memcmp(header.data(),"XMP ",4)==0)return readBytes(file,size);
    file.seekg(size+(size&1),std::ios::cur);
  }
  return {};
}
std::string jpegPacket(std::ifstream& file) {
  static constexpr char signature[]="http://ns.adobe.com/xap/1.0/";
  std::array<std::uint8_t,4> marker{};
  while(file.read(reinterpret_cast<char*>(marker.data()),4)) {
    if(marker[0]!=0xff || marker[1]==0xd9 || marker[1]==0xda)return {};
    const std::uint32_t size=(marker[2]<<8)|marker[3];if(size<2)return {};
    if(marker[1]==0xe1 && size-2>sizeof(signature)) {
      auto data=readBytes(file,size-2);
      if(data.size()>sizeof(signature) && std::memcmp(data.data(),signature,sizeof(signature))==0)return data.substr(sizeof(signature));
      continue;
    }
    file.seekg(size-2,std::ios::cur);
  }
  return {};
}
std::string pngPacket(std::ifstream& file) {
  std::array<std::uint8_t,8> header{};
  while(file.read(reinterpret_cast<char*>(header.data()),8)) {
    const auto size=big(header.data());
    if(std::memcmp(header.data()+4,"IEND",4)==0)return {};
    if(std::memcmp(header.data()+4,"iTXt",4)==0 && size<=maxPacket) {
      const auto data=readBytes(file,size);file.seekg(4,std::ios::cur);
      static constexpr char keyword[]="XML:com.adobe.xmp";
      if(data.size()<sizeof(keyword)+2 || std::memcmp(data.data(),keyword,sizeof(keyword))!=0)continue;
      // Compressed iTXt would need zlib; XMP packets are stored uncompressed in practice.
      if(data[sizeof(keyword)]!=0)continue;
      auto at=data.find('\0',sizeof(keyword)+2);if(at==std::string::npos)continue;
      at=data.find('\0',at+1);if(at==std::string::npos)continue;
      return data.substr(at+1);
    }
    file.seekg(std::streamoff(size)+4,std::ios::cur);
  }
  return {};
}
}
std::vector<std::string> xmpPacketKeywords(const std::string& packet) {
  std::set<std::string> seen;std::vector<std::string> result;
  auto add=[&](std::string value){if(!value.empty() && seen.insert(value).second)result.push_back(std::move(value));};
  for(auto& value:listItems(packet,"dc:subject"))add(std::move(value));
  for(auto& value:listItems(packet,"lr:hierarchicalSubject")) {
    const auto bar=value.rfind('|');add(trim(bar==std::string::npos?value:value.substr(bar+1)));
  }
  return result;
}
std::string embeddedXmpPacket(const std::filesystem::path& image) {
  std::ifstream file(image,std::ios::binary);std::array<std::uint8_t,12> head{};
  if(!file.read(reinterpret_cast<char*>(head.data()),12))return {};
  if(std::memcmp(head.data(),"RIFF",4)==0 && std::memcmp(head.data()+8,"WEBP",4)==0)return webpPacket(file);
  if(head[0]==0xff && head[1]==0xd8){file.seekg(2);return jpegPacket(file);}
  if(std::memcmp(head.data(),"\x89PNG\r\n\x1a\n",8)==0){file.seekg(8);return pngPacket(file);}
  return {};
}
std::vector<std::string> sidecarXmpKeywords(const std::filesystem::path& image) {
  std::vector<std::string> result;
  auto withExtension=image;withExtension+=".xmp";
  auto withStem=image;withStem.replace_extension(".xmp");
  for(const auto& sidecar:{withExtension,withStem}) {
    std::error_code ec;const auto size=std::filesystem::file_size(sidecar,ec);
    if(ec || size>maxPacket)continue;
    std::ifstream file(sidecar,std::ios::binary);std::string packet(size,'\0');
    if(!file.read(packet.data(),std::streamsize(size)))continue;
    for(auto& value:xmpPacketKeywords(packet))if(std::ranges::find(result,value)==result.end())result.push_back(std::move(value));
  }
  return result;
}
}
