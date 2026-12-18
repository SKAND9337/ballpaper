#include "facets.h"
#include "library.h"
#include "xmp_keywords.h"
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <limits>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <random>
#include <thread>
#include <unordered_map>

namespace ballpaper {
namespace {
constexpr std::uint32_t cacheMagic=0x31434642;
// Bump when the signature maths changes so stale cached groups are recomputed.
constexpr std::uint32_t cacheVersion=2;
std::uint64_t facetKey(const Item& item) {
  std::error_code ec;const auto size=fs::file_size(item.path,ec);if(ec)return 0;
  const auto modified=fs::last_write_time(item.path,ec);if(ec)return 0;
  const auto key=fs::absolute(item.path).string()+"|"+std::to_string(size)+"|"+std::to_string(modified.time_since_epoch().count());
  std::uint64_t hash=14695981039346656037ULL;for(unsigned char c:key){hash^=c;hash*=1099511628211ULL;}
  return hash;
}
const std::array<float,256>& linearTable() {
  static const auto table=[]{std::array<float,256> t{};for(int i=0;i<256;++i){const float c=i/255.F;t[i]=c<=.04045F?c/12.92F:std::pow((c+.055F)/1.055F,2.4F);}return t;}();
  return table;
}
std::array<float,3> lab(float r,float g,float b) {
  const float x=(.4124F*r+.3576F*g+.1805F*b)/.95047F,y=.2126F*r+.7152F*g+.0722F*b,z=(.0193F*r+.1192F*g+.9505F*b)/1.08883F;
  auto f=[](float t){return t>.008856F?std::cbrt(t):7.787F*t+16.F/116;};
  return {116*f(y)-16,500*(f(x)-f(y)),200*(f(y)-f(z))};
}
fs::path cacheFile(){return cachePath()/"facets.bin";}
void put(std::string& out,const void* data,std::size_t size){out.append(static_cast<const char*>(data),size);}
std::unordered_map<std::uint64_t,FacetSignature> readCache() {
  std::unordered_map<std::uint64_t,FacetSignature> cache;
  std::ifstream file(cacheFile(),std::ios::binary);std::array<std::uint32_t,3> header{};
  if(!file.read(reinterpret_cast<char*>(header.data()),sizeof(header)) || header[0]!=cacheMagic || header[1]!=cacheVersion || header[2]>1000000)return cache;
  for(std::uint32_t i=0;i<header[2];++i) {
    std::uint64_t key=0;FacetSignature s;std::uint8_t keywords=0;
    if(!file.read(reinterpret_cast<char*>(&key),8) || !file.read(reinterpret_cast<char*>(&s.colourBin),1)
        || !file.read(reinterpret_cast<char*>(s.colour.data()),3) || !file.read(reinterpret_cast<char*>(s.gist.data()),s.gist.size())
        || !file.read(reinterpret_cast<char*>(&keywords),1))return {};
    for(int k=0;k<keywords;++k) {
      std::uint16_t length=0;if(!file.read(reinterpret_cast<char*>(&length),2))return {};
      std::string word(length,'\0');if(!file.read(word.data(),length))return {};
      s.keywords.push_back(std::move(word));
    }
    s.valid=true;cache.emplace(key,std::move(s));
  }
  return cache;
}
void writeCache(const std::vector<std::pair<std::uint64_t,const FacetSignature*>>& entries) {
  std::string out;const std::array<std::uint32_t,3> header{cacheMagic,cacheVersion,static_cast<std::uint32_t>(entries.size())};
  put(out,header.data(),sizeof(header));
  for(const auto& [key,s]:entries) {
    put(out,&key,8);put(out,&s->colourBin,1);put(out,s->colour.data(),3);put(out,s->gist.data(),s->gist.size());
    const auto keywords=static_cast<std::uint8_t>(std::min<std::size_t>(s->keywords.size(),255));put(out,&keywords,1);
    for(std::size_t k=0;k<keywords;++k) {
      const auto length=static_cast<std::uint16_t>(std::min<std::size_t>(s->keywords[k].size(),65535));
      put(out,&length,2);put(out,s->keywords[k].data(),length);
    }
  }
  writeFileAtomic(cacheFile(),out);
}
float distance(const std::vector<float>& points,std::size_t a,const std::vector<float>& centres,std::size_t b,std::size_t d) {
  float sum=0;for(std::size_t i=0;i<d;++i){const float x=points[a*d+i]-centres[b*d+i];sum+=x*x;}
  return sum;
}
// Fixed seeding keeps the same library grouped the same way on every open.
std::vector<std::size_t> kmeans(const std::vector<float>& points,std::size_t n,std::size_t d,std::size_t k,std::vector<float>& centres) {
  std::mt19937 random(0x62616c6c);centres.assign(k*d,0);
  std::vector<float> nearest(n,std::numeric_limits<float>::max());
  std::size_t first=std::uniform_int_distribution<std::size_t>(0,n-1)(random);
  std::copy_n(points.begin()+first*d,d,centres.begin());
  for(std::size_t c=1;c<k;++c) {
    double total=0;
    for(std::size_t i=0;i<n;++i){nearest[i]=std::min(nearest[i],distance(points,i,centres,c-1,d));total+=nearest[i];}
    double pick=std::uniform_real_distribution<double>(0,total)(random);std::size_t chosen=n-1;
    for(std::size_t i=0;i<n;++i){pick-=nearest[i];if(pick<=0){chosen=i;break;}}
    std::copy_n(points.begin()+chosen*d,d,centres.begin()+c*d);
  }
  std::vector<std::size_t> label(n,0);
  for(int iteration=0;iteration<30;++iteration) {
    bool moved=iteration==0;
    for(std::size_t i=0;i<n;++i) {
      std::size_t best=0;float bestDistance=std::numeric_limits<float>::max();
      for(std::size_t c=0;c<k;++c){const float v=distance(points,i,centres,c,d);if(v<bestDistance){bestDistance=v;best=c;}}
      if(label[i]!=best){label[i]=best;moved=true;}
    }
    if(!moved)break;
    std::vector<float> sum(k*d,0);std::vector<std::size_t> size(k,0);
    for(std::size_t i=0;i<n;++i){++size[label[i]];for(std::size_t j=0;j<d;++j)sum[label[i]*d+j]+=points[i*d+j];}
    for(std::size_t c=0;c<k;++c) {
      if(!size[c])continue;
      for(std::size_t j=0;j<d;++j)centres[c*d+j]=sum[c*d+j]/size[c];
    }
  }
  return label;
}
}
FacetSignature facetSignature(const std::uint8_t* rgba,int width,int height) {
  FacetSignature s;if(!rgba || width<=0 || height<=0)return s;
  const auto& linear=linearTable();
  std::array<double,facetHueBins> weight{};std::array<std::array<double,3>,facetHueBins> tint{};
  double luminance=0,mean[3]{};std::size_t colourful=0;const std::size_t total=std::size_t(width)*height;
  for(int y=0;y<height;++y)for(int x=0;x<width;++x) {
    const auto* p=rgba+(std::size_t(y)*width+x)*4;
    const float r=p[0]/255.F,g=p[1]/255.F,b=p[2]/255.F,high=std::max({r,g,b}),low=std::min({r,g,b});
    const float saturation=high>0?(high-low)/high:0;
    luminance+=.2126*linear[p[0]]+.7152*linear[p[1]]+.0722*linear[p[2]];
    for(int c=0;c<3;++c)mean[c]+=p[c];
    if(saturation<=.25F || high<=.15F)continue;
    ++colourful;
    float hue=0;const float span=high-low;
    if(high==r)hue=60*std::fmod((g-b)/span+6,6.F);else if(high==g)hue=60*((b-r)/span+2);else hue=60*((r-g)/span+4);
    const int bin=int((hue+15)/30)%facetHueBins;const double w=double(saturation)*high;
    weight[bin]+=w;for(int c=0;c<3;++c)tint[bin][c]+=w*p[c];
  }
  // Mostly-grey images are grouped by brightness; a few coloured pixels should not decide their hue.
  if(colourful*10<total) {
    const double average=luminance/total;
    s.colourBin=average<.05?facetDark:average<.35?facetGrey:facetLight;
    for(int c=0;c<3;++c)s.colour[c]=static_cast<std::uint8_t>(mean[c]/total);
  }else{
    const auto bin=std::max_element(weight.begin(),weight.end())-weight.begin();
    s.colourBin=static_cast<std::uint8_t>(bin);
    for(int c=0;c<3;++c)s.colour[c]=static_cast<std::uint8_t>(std::clamp(tint[bin][c]/weight[bin],0.,255.));
  }
  // Gist: a 4x4x4 Lab histogram (what colours, how much), a 4x4 Lab layout (where) and 4x4 edge density (how busy).
  std::vector<std::array<float,3>> pixelsLab(total);
  for(std::size_t i=0;i<total;++i){const auto* p=rgba+i*4;pixelsLab[i]=lab(linear[p[0]],linear[p[1]],linear[p[2]]);}
  std::array<double,64> histogram{};std::array<std::array<double,3>,16> layout{};std::array<double,16> edges{};std::array<int,16> layoutCount{};
  auto band=[](float v,float low,float high){return std::clamp(int((v-low)/(high-low)*4),0,3);};
  for(int y=0;y<height;++y)for(int x=0;x<width;++x) {
    const auto& v=pixelsLab[std::size_t(y)*width+x];
    ++histogram[band(v[0],0,100)*16+band(v[1],-40,40)*4+band(v[2],-40,40)];
    const int at=(y*4/height)*4+x*4/width;++layoutCount[at];for(int c=0;c<3;++c)layout[at][c]+=v[c];
    if(x+1<width && y+1<height) {
      const float dx=pixelsLab[std::size_t(y)*width+x+1][0]-v[0],dy=pixelsLab[std::size_t(y+1)*width+x][0]-v[0];
      edges[at]+=std::sqrt(dx*dx+dy*dy);
    }
  }
  // Square-root histogram weights make Euclidean distance behave like a proper histogram distance.
  for(int i=0;i<64;++i)s.gist[i]=static_cast<std::uint8_t>(std::clamp(std::sqrt(histogram[i]/total)*255,0.,255.));
  for(int i=0;i<16;++i) {
    const double n=std::max(1,layoutCount[i]);
    s.gist[64+i*3]=static_cast<std::uint8_t>(std::clamp(layout[i][0]/n*2.55,0.,255.));
    s.gist[64+i*3+1]=static_cast<std::uint8_t>(std::clamp(layout[i][1]/n+128,0.,255.));
    s.gist[64+i*3+2]=static_cast<std::uint8_t>(std::clamp(layout[i][2]/n+128,0.,255.));
    s.gist[112+i]=static_cast<std::uint8_t>(std::clamp(edges[i]/n*8,0.,255.));
  }
  s.valid=true;return s;
}
std::vector<FacetSignature> facetSignatures(const std::vector<Item>& items,const FacetPixels& pixels,const std::atomic_bool* alive) {
  auto cache=readCache();std::vector<FacetSignature> result(items.size());std::vector<std::uint64_t> keys(items.size());
  std::vector<std::size_t> missing;
  for(std::size_t i=0;i<items.size();++i) {
    keys[i]=facetKey(items[i]);
    if(const auto found=cache.find(keys[i]);keys[i] && found!=cache.end())result[i]=found->second;else if(keys[i])missing.push_back(i);
  }
  if(!missing.empty()) {
    std::atomic_size_t next=0;
    auto work=[&]{
      for(std::size_t at=next++;at<missing.size();at=next++) {
        if(alive && !*alive)return;
        const auto i=missing[at];
        if(auto image=pixels(items[i])){const auto& [rgba,w,h]=*image;result[i]=facetSignature(rgba.data(),w,h);}
        if(!isVideo(items[i].path))result[i].keywords=xmpPacketKeywords(embeddedXmpPacket(items[i].path));
      }
    };
    std::vector<std::jthread> workers;const auto count=std::clamp<unsigned>(std::thread::hardware_concurrency()/2,1,4);
    for(unsigned w=1;w<count;++w)workers.emplace_back(work);
    work();workers.clear();
    if(alive && !*alive)return result;
    std::vector<std::pair<std::uint64_t,const FacetSignature*>> entries;
    for(std::size_t i=0;i<items.size();++i)if(keys[i] && result[i].valid)entries.emplace_back(keys[i],&result[i]);
    try{writeCache(entries);}catch(const std::exception&){}
  }
  return result;
}
std::string facetSeries(const std::string& stem) {
  auto end=stem.size();while(end>0 && std::isdigit(static_cast<unsigned char>(stem[end-1])))--end;
  if(end==stem.size() || end<2 || (stem[end-1]!='-' && stem[end-1]!='_'))return stem;
  return stem.substr(0,end-1);
}
FacetIndex buildFacets(const std::vector<Item>& items,const fs::path& library,const std::vector<FacetSignature>& signatures,const Json& annotations) {
  FacetIndex index;const auto n=items.size();index.itemCount=n;
  index.colourOf.assign(n,std::nullopt);index.contentOf.assign(n,std::nullopt);index.tagsOf.assign(n,{});
  // Colour: one moon per bin big enough to be worth a click.
  const std::size_t minimum=std::max<std::size_t>(3,n/200);
  std::array<std::vector<std::size_t>,facetColourBins> bins;
  for(std::size_t i=0;i<n && i<signatures.size();++i)if(signatures[i].valid && signatures[i].colourBin<facetColourBins)bins[signatures[i].colourBin].push_back(i);
  for(int bin=0;bin<facetColourBins;++bin) {
    if(bins[bin].size()<minimum)continue;
    FacetGroup group{FacetFamily::Colour};group.members=bins[bin];
    for(int c=0;c<3;++c) {
      std::vector<std::uint8_t> channel;for(auto i:group.members)channel.push_back(signatures[i].colour[c]);
      std::nth_element(channel.begin(),channel.begin()+channel.size()/2,channel.end());group.colour[c]=channel[channel.size()/2];
    }
    group.face=group.members.front();
    for(auto i:group.members)index.colourOf[i]=index.groups.size();
    index.groups.push_back(std::move(group));
  }
  // Content: look-alike clusters, each shown by its most typical member.
  std::vector<std::size_t> valid;for(std::size_t i=0;i<n && i<signatures.size();++i)if(signatures[i].valid)valid.push_back(i);
  const std::size_t k=std::clamp<std::size_t>(std::lround(std::sqrt(double(valid.size()))/4),4,10);
  if(valid.size()>=k*2) {
    constexpr std::size_t d=facetGistCells*facetGistCells*3;std::vector<float> points(valid.size()*d);
    // Layout counts for less than colour mix and busyness, so framing alone does not split a group.
    for(std::size_t i=0;i<valid.size();++i)for(std::size_t j=0;j<d;++j)points[i*d+j]=signatures[valid[i]].gist[j]*(j>=64 && j<112?.5F:1.F);
    std::vector<float> centres;const auto label=kmeans(points,valid.size(),d,k,centres);
    std::vector<FacetGroup> clusters(k);std::vector<float> best(k,std::numeric_limits<float>::max());
    for(std::size_t i=0;i<valid.size();++i) {
      auto& group=clusters[label[i]];group.family=FacetFamily::Content;group.members.push_back(valid[i]);
      const float v=distance(points,i,centres,label[i],d);if(v<best[label[i]]){best[label[i]]=v;group.face=valid[i];}
    }
    std::erase_if(clusters,[](const auto& g){return g.members.empty();});
    std::stable_sort(clusters.begin(),clusters.end(),[](const auto& a,const auto& b){return a.members.size()>b.members.size();});
    for(auto& group:clusters){for(auto i:group.members)index.contentOf[i]=index.groups.size();index.groups.push_back(std::move(group));}
  }
  // Tags: user and XMP tags first, then the groups the filesystem implies.
  std::map<std::string,FacetGroup> named,folders,series;std::map<std::string,std::string> seriesName;
  for(std::size_t i=0;i<n;++i) {
    const fs::path path(items[i].path);
    auto add=[&](std::map<std::string,FacetGroup>& into,const std::string& key,const std::string& name,TagKind kind) {
      auto& group=into[key];if(group.members.empty()){group.family=FacetFamily::Tag;group.kind=kind;group.name=name;group.face=i;}
      if(kind==TagKind::User)group.kind=TagKind::User;
      if(group.members.empty() || group.members.back()!=i)group.members.push_back(i);
    };
    if(annotations.is_object() && annotations.contains("items"))
      for(const auto& tag:libraryAnnotation(annotations,path).value("tags",std::vector<std::string>{}))add(named,lower(tag),lower(tag),TagKind::User);
    if(i<signatures.size())for(const auto& word:signatures[i].keywords)add(named,lower(word),lower(word),TagKind::Keyword);
    if(!isVideo(path))for(const auto& word:sidecarXmpKeywords(path))add(named,lower(word),lower(word),TagKind::Keyword);
    if(!library.empty()) {
      const auto relative=path.parent_path().lexically_normal().lexically_relative(library.lexically_normal());
      if(!relative.empty() && relative!="." && *relative.begin()!="..")add(folders,relative.generic_string(),relative.generic_string(),TagKind::Folder);
    }
    const auto base=facetSeries(path.stem().string());add(series,lower(base),base,TagKind::Series);
  }
  std::vector<FacetGroup> tags;
  auto take=[&](std::map<std::string,FacetGroup>& from,std::size_t least) {
    std::vector<FacetGroup> part;for(auto& [key,group]:from)if(group.members.size()>=least)part.push_back(std::move(group));
    std::stable_sort(part.begin(),part.end(),[](const auto& a,const auto& b){return a.members.size()>b.members.size();});
    for(auto& group:part)tags.push_back(std::move(group));
  };
  take(named,1);take(folders,1);take(series,2);
  for(auto& group:tags){for(auto i:group.members)index.tagsOf[i].push_back(index.groups.size());index.groups.push_back(std::move(group));}
  return index;
}
std::vector<std::size_t> FacetIndex::family(FacetFamily value) const {
  std::vector<std::size_t> ids;for(std::size_t g=0;g<groups.size();++g)if(groups[g].family==value)ids.push_back(g);
  return ids;
}
bool FacetIndex::matches(std::size_t item,const FacetSelection& selection) const {
  if(selection.colour && colourOf[item]!=selection.colour)return false;
  if(selection.content && contentOf[item]!=selection.content)return false;
  if(selection.tag && std::ranges::find(tagsOf[item],*selection.tag)==tagsOf[item].end())return false;
  return true;
}
std::vector<std::size_t> FacetIndex::visible(const FacetSelection& selection) const {
  std::vector<std::size_t> result;
  for(std::size_t i=0;i<itemCount;++i)if(matches(i,selection))result.push_back(i);
  return result;
}
// A moon's count ignores its own family's choice, so switching within a family always shows real sizes.
std::size_t FacetIndex::count(std::size_t group,const FacetSelection& selection) const {
  if(group>=groups.size())return 0;
  auto others=selection;others.of(groups[group].family).reset();
  return std::ranges::count_if(groups[group].members,[&](auto i){return matches(i,others);});
}
}
