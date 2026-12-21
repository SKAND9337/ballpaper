#include "facets.h"
#include "xmp_keywords.h"
#include <atomic>
#include <cstring>
#include <fstream>
#include <iostream>
#include <unistd.h>
using namespace ballpaper;
void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
std::vector<std::uint8_t> solid(int w,int h,std::uint8_t r,std::uint8_t g,std::uint8_t b) {
  std::vector<std::uint8_t> p(std::size_t(w)*h*4);
  for(std::size_t i=0;i<p.size();i+=4){p[i]=r;p[i+1]=g;p[i+2]=b;p[i+3]=255;}
  return p;
}
void write(const fs::path& path,const std::string& bytes){std::ofstream(path,std::ios::binary)<<bytes;}
std::string le32(std::uint32_t v){return std::string{char(v&255),char((v>>8)&255),char((v>>16)&255),char(v>>24)};}
std::string be32(std::uint32_t v){return std::string{char(v>>24),char((v>>16)&255),char((v>>8)&255),char(v&255)};}
int main() {
  char pattern[]="/tmp/ballpaper-facets-XXXXXX";const fs::path root=mkdtemp(pattern);
  try {
    setenv("XDG_CACHE_HOME",(root/"cache").c_str(),1);setenv("XDG_CONFIG_HOME",(root/"config").c_str(),1);
    // Colour bins follow the dominant hue; grey images sort by brightness instead.
    auto bin=[](std::uint8_t r,std::uint8_t g,std::uint8_t b){auto p=solid(16,9,r,g,b);return facetSignature(p.data(),16,9).colourBin;};
    check(bin(220,30,30)==0,"Red was not binned as red");
    check(bin(40,60,230)==8,"Blue was not binned as blue");
    check(bin(150,60,230)==9,"Violet was not binned as violet");
    check(bin(8,8,8)==facetDark && bin(90,90,90)==facetGrey && bin(230,230,230)==facetLight,"Neutral brightness bins failed");
    auto sparse=solid(20,10,10,10,10);for(int i=0;i<4;++i){sparse[i*4]=255;sparse[i*4+1]=0;sparse[i*4+2]=0;}
    check(facetSignature(sparse.data(),20,10).colourBin==facetDark,"A few coloured pixels decided a grey image's hue");
    check(!facetSignature(nullptr,0,0).valid,"Empty image produced a signature");

    check(facetSeries("Alliance Tournament XXI-12")=="Alliance Tournament XXI","Series suffix not stripped");
    check(facetSeries("V-3YG7-32")=="V-3YG7" && facetSeries("snow_4")=="snow","Series separators failed");
    check(facetSeries("319-3D")=="319-3D" && facetSeries("Sparkle")=="Sparkle" && facetSeries("-5")=="-5","Non-series names changed");

    // XMP keywords: dc:subject and the leaf of lr:hierarchicalSubject, entities decoded, duplicates dropped.
    const std::string packet=R"(<x:xmpmeta><rdf:RDF><rdf:Description>
      <dc:subject><rdf:Bag><rdf:li>Space &amp; Ships</rdf:li><rdf:li> nebula </rdf:li><rdf:li>caf&#233;</rdf:li></rdf:Bag></dc:subject>
      <dc:subjectiveness>ignored</dc:subjectiveness>
      <lr:hierarchicalSubject><rdf:Bag><rdf:li>places|norway|oslo</rdf:li><rdf:li>nebula</rdf:li></rdf:Bag></lr:hierarchicalSubject>
    </rdf:Description></rdf:RDF></x:xmpmeta>)";
    const auto words=xmpPacketKeywords(packet);
    check((words==std::vector<std::string>{"Space & Ships","nebula","caf\xc3\xa9","oslo"}),"XMP keywords parsed wrong");
    check(xmpPacketKeywords("<dc:subject><rdf:Bag/></dc:subject>").empty(),"Empty bag produced keywords");
    const std::string small=R"(<dc:subject><rdf:Bag><rdf:li>fleet</rdf:li></rdf:Bag></dc:subject>)";
    fs::create_directories(root/"lib/sub");
    const std::string vp8x="VP8X"+le32(10)+std::string(10,'\0');
    const std::string xmp="XMP "+le32(small.size())+small+(small.size()%2?std::string(1,'\0'):"");
    const std::string body="WEBP"+vp8x+"ICCP"+le32(3)+"abc"+std::string(1,'\0')+xmp;
    write(root/"lib/a.webp","RIFF"+le32(body.size())+body);
    check(xmpPacketKeywords(embeddedXmpPacket(root/"lib/a.webp"))==std::vector<std::string>{"fleet"},"WebP XMP chunk missed");
    const std::string app1=std::string("http://ns.adobe.com/xap/1.0/")+'\0'+small;
    write(root/"lib/b.jpg",std::string("\xff\xd8\xff\xe0",4)+std::string{0,4}+"xx"+std::string("\xff\xe1",2)+std::string{char((app1.size()+2)>>8),char((app1.size()+2)&255)}+app1+std::string("\xff\xda",2));
    check(xmpPacketKeywords(embeddedXmpPacket(root/"lib/b.jpg"))==std::vector<std::string>{"fleet"},"JPEG APP1 XMP missed");
    const std::string itxt=std::string("XML:com.adobe.xmp")+'\0'+'\0'+'\0'+'\0'+'\0'+small;
    write(root/"lib/c.png",std::string("\x89PNG\r\n\x1a\n",8)+be32(13)+"IHDR"+std::string(13,'\0')+"0000"+be32(itxt.size())+"iTXt"+itxt+"0000"+be32(0)+"IEND0000");
    check(xmpPacketKeywords(embeddedXmpPacket(root/"lib/c.png"))==std::vector<std::string>{"fleet"},"PNG iTXt XMP missed");
    write(root/"lib/d.png",std::string("\x89PNG\r\n\x1a\n",8)+be32(0)+"IEND0000");
    check(embeddedXmpPacket(root/"lib/d.png").empty(),"Plain PNG produced XMP");
    write(root/"lib/sub/e-1.jpg","x");write(root/"lib/sub/e-1.jpg.xmp",small);
    write(root/"lib/sub/e-2.jpg","x");write(root/"lib/sub/e-2.xmp",R"(<dc:subject><rdf:Bag><rdf:li>Moon</rdf:li></rdf:Bag></dc:subject>)");
    check(sidecarXmpKeywords(root/"lib/sub/e-1.jpg")==std::vector<std::string>{"fleet"},"darktable-style sidecar missed");
    check(sidecarXmpKeywords(root/"lib/sub/e-2.jpg")==std::vector<std::string>{"Moon"},"Stem sidecar missed");

    // Signatures are cached: a second pass never asks for pixels.
    std::vector<Item> items;
    const std::array<std::array<std::uint8_t,3>,4> colours{{{220,30,30},{40,60,230},{220,40,20},{30,70,220}}};
    for(int i=0;i<24;++i) {
      const auto name=i<6?"alpha-"+std::to_string(i):i<9?"beta-"+std::to_string(i):"single"+std::to_string(i);
      const auto path=root/"lib"/(i%3==1?"sub":"")/(name+".png");write(path,std::string(i+1,'p'));items.push_back({path.string(),name});
    }
    // facetSignatures calls this from several worker threads.
    std::atomic_int calls=0;
    FacetPixels pixels=[&](const Item& item)->std::optional<std::tuple<std::vector<std::uint8_t>,int,int>> {
      ++calls;const auto i=std::size_t(&item-items.data());const auto& c=colours[i%4];
      return std::tuple{solid(16,9,c[0],c[1],c[2]),16,9};
    };
    const auto first=facetSignatures(items,pixels);check(calls==24,"Every item was not measured once");
    const auto second=facetSignatures(items,pixels);check(calls==24,"Cached signatures were measured again");
    check(second[5].colourBin==first[5].colourBin && second[5].gist==first[5].gist,"Cache changed a signature");
    write(items[0].path,"changed");facetSignatures(items,pixels);check(calls==25,"A changed file kept its stale signature");

    const Json annotations={{"version",1},{"items",{{items[3].path,{{"tags",{"favourite-ships"}}}},{items[4].path,{{"tags",{"favourite-ships"}}}}}}};
    const auto index=buildFacets(items,root/"lib",second,annotations);
    const auto colour=index.family(FacetFamily::Colour),content=index.family(FacetFamily::Content),tags=index.family(FacetFamily::Tag);
    check(colour.size()==2,"Red and blue groups expected");
    check(!content.empty() && content.size()<=10,"Content clusters out of range");
    check(buildFacets(items,root/"lib",second,annotations).contentOf==index.contentOf,"Clustering is not deterministic");
    auto tag=[&](const std::string& name){auto at=std::ranges::find_if(tags,[&](auto g){return index.groups[g].name==name;});return at==tags.end()?std::optional<std::size_t>{}:std::optional<std::size_t>(*at);};
    check(tag("favourite-ships") && index.groups[*tag("favourite-ships")].kind==TagKind::User,"User tag missing");
    check(tag("sub") && index.groups[*tag("sub")].kind==TagKind::Folder && index.groups[*tag("sub")].members.size()==8,"Folder tag wrong");
    check(tag("alpha") && index.groups[*tag("alpha")].members.size()==6 && tag("beta"),"Series tags missing");
    check(!tag("single10"),"A one-file series became a tag");
    check(index.groups[tags.front()].kind==TagKind::User,"User tags must come first");

    // One moon per family; families AND together; a moon's count ignores its own family.
    FacetSelection selection;selection.colour=colour[0];
    const auto red=index.visible(selection);check(red.size()==12,"Colour filter wrong");
    selection.tag=*tag("sub");
    const auto both=index.visible(selection);check(both.size()==4,"Red items in sub expected");
    check(std::ranges::all_of(both,[&](auto i){return index.colourOf[i]==colour[0] && fs::path(items[i].path).parent_path().filename()=="sub";}),"Families did not AND");
    check(index.count(colour[1],selection)==index.visible({colour[1],std::nullopt,*tag("sub")}).size(),"Count did not ignore its own family");
    check(index.visible({}).size()==items.size(),"Empty selection hid items");
    std::cout<<"facets ok\n";
  }catch(const std::exception& e){std::cerr<<e.what()<<"\n";fs::remove_all(root);return 1;}
  fs::remove_all(root);
}
