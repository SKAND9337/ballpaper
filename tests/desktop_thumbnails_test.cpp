#include "desktop_thumbnails.h"
#include "image_adjustments.h"
#include <png.h>
#include <webp/encode.h>
#include <array>
#include <fstream>
#include <iostream>
#include <map>
#include <sys/stat.h>
#include <unistd.h>
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb/stb_image_write.h>
using namespace ballpaper;
void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
using Text=std::map<std::string,std::string>;
// An independent desktop writer: no Ballpaper-only metadata is required. Put
// text after IDAT too, as PNG permits and some thumbnail generators do.
void externalPng(const fs::path& path,int width,int height,const Text& attributes,bool trailing=false) {
  fs::create_directories(path.parent_path());
  FILE* file=fopen(path.c_str(),"wb");check(file,"Cannot create desktop fixture");
  auto* png=png_create_write_struct(PNG_LIBPNG_VER_STRING,nullptr,nullptr,nullptr);
  auto* info=png_create_info_struct(png);check(png && info,"Cannot create PNG fixture writer");
  std::vector<std::uint8_t> pixels(std::size_t(width)*height*4,255);
  for(std::size_t i=0;i<pixels.size();i+=4){pixels[i]=190;pixels[i+1]=60;pixels[i+2]=20;}
  std::vector<png_text> text;
  for(const auto& [key,value]:attributes){png_text t{};t.key=const_cast<char*>(key.c_str());t.text=const_cast<char*>(value.c_str());t.compression=PNG_TEXT_COMPRESSION_NONE;text.push_back(t);}
  png_init_io(png,file);png_set_IHDR(png,info,width,height,8,PNG_COLOR_TYPE_RGBA,PNG_INTERLACE_NONE,PNG_COMPRESSION_TYPE_DEFAULT,PNG_FILTER_TYPE_DEFAULT);
  if(!trailing)png_set_text(png,info,text.data(),text.size());
  png_write_info(png,info);
  for(int y=0;y<height;++y)png_write_row(png,pixels.data()+std::size_t(y)*width*4);
  if(trailing)png_set_text(png,info,text.data(),text.size());
  png_write_end(png,info);png_destroy_write_struct(&png,&info);fclose(file);
}
Text metadata(const DesktopThumbnailSource& source) {
  return {{"Thumb::URI",source.uri},{"Thumb::MTime",std::to_string(source.seconds)},
    {"Thumb::Size",std::to_string(source.size)},{"Thumb::Image::Width","1600"},{"Thumb::Image::Height","900"}};
}
int main() {
  char pattern[]="/tmp/ballpaper-desktop-thumbnails-XXXXXX";const fs::path root=mkdtemp(pattern);
  try {
    setenv("XDG_CACHE_HOME",(root/"cache").c_str(),1);setenv("XDG_CONFIG_HOME",(root/"config").c_str(),1);
    // Deliberately undecodable: a successful load proves it used another app's cache.
    const auto original=root/"space #% café.jpg";{std::ofstream file(original);file<<"not a JPEG";}
    auto source=desktopThumbnailSource(original);check(source.has_value(),"Missing local source identity");
    check(source->uri.find("space%20%23%25%20caf%C3%A9.jpg")!=std::string::npos,"File URI escaping is incompatible");
    auto reference=*source;reference.uri="file:///home/jens/photos/me.png";
    check(desktopThumbnailPath(reference,128).filename()=="c6ee772d9e49320e97ec29a7eb5b1697.png","Desktop cache filename differs from specification");
    check(desktopThumbnailTier(64)==128 && desktopThumbnailTier(768)==1024 && !desktopThumbnailTier(2048),"Invalid desktop tier mapping");
    const auto shared=desktopThumbnailPath(*source,512);
    externalPng(shared,512,288,metadata(*source),true);
    RasterDecoder decoder;
    const auto image=decoder.loadFile(original.string(),256,false);
    check(image && image->width==256 && image->height==144 && image->sourceWidth==1600 && image->sourceHeight==900,"Did not reuse a larger desktop thumbnail");
    check(!fs::exists(desktopThumbnailPath(*source,256)),"Cache hit wrote a redundant smaller tier");
    const auto hit=warmThumbnail(original,256,1);
    check(!hit.created && !hit.failed && !hit.full,"Cached source consumed write allowance");
    check(!decoder.loadFile(original.string(),1024,false),"Small cached thumbnail was upscaled for a larger request");
    externalPng(shared,256,144,metadata(*source));
    check(!readDesktopThumbnail(*source,512),"Undersized pixels were trusted solely because of their tier directory");
    externalPng(shared,512,288,metadata(*source),true);
    check(!decoder.loadFile(original.string(),0,false),"Full-resolution load used a thumbnail");
    // Private adjustments are applied after the shared image is read.
    saveImageAdjustments(original,{120});auto expected=image->rgba;adjustImagePixels(expected,{120});
    const auto adjusted=decoder.loadFile(original.string(),256,false);
    check(adjusted && adjusted->rgba==expected,"Shared cache ignored image adjustments");
    const auto unchanged=readDesktopThumbnail(*source,256);
    check(unchanged && unchanged->rgba==image->rgba,"Image adjustments polluted shared pixels");
    saveImageAdjustments(original,{});
    // Required identity and optional metadata must match exactly.
    for(const auto& key:{"Thumb::URI","Thumb::MTime","Thumb::Size"}) {
      auto text=metadata(*source);text[key]="wrong";externalPng(shared,512,288,text);
      check(!readDesktopThumbnail(*source,256),"Invalid cache metadata accepted");
    }
    auto text=metadata(*source);text.erase("Thumb::MTime");externalPng(shared,512,288,text);
    check(!readDesktopThumbnail(*source,256),"Missing modification time accepted");
    text=metadata(*source);text.erase("Thumb::Size");externalPng(shared,512,288,text);
    check(readDesktopThumbnail(*source,256).has_value(),"Optional size was incorrectly required");
    {std::ofstream file(shared);file<<"corrupt PNG";}
    check(!readDesktopThumbnail(*source,256),"Corrupt cache was accepted");
    // Migrate the previous private format without decoding the invalid original.
    const std::string key=fs::absolute(original).string()+"|"+std::to_string(fs::file_size(original))+"|"
      +std::to_string(fs::last_write_time(original).time_since_epoch().count())+"|256|fit-v1";
    std::uint64_t hash=14695981039346656037ULL;
    for(unsigned char c:key){hash^=c;hash*=1099511628211ULL;}
    const auto legacy=root/"cache/ballpaper/thumbnails/256"/(std::to_string(hash)+".thumb");
    fs::create_directories(legacy.parent_path());
    std::vector<std::uint8_t> legacyPixels(256*144*4,255);std::uint8_t* encoded=nullptr;
    const auto length=WebPEncodeLosslessRGBA(legacyPixels.data(),256,144,256*4,&encoded);
    check(length>0,"Cannot encode legacy fixture");
    const std::array<std::uint32_t,5> header{0x50544832,256,144,1600,900};
    {std::ofstream out(legacy,std::ios::binary);out.write(reinterpret_cast<const char*>(header.data()),sizeof(header));
      out.write(reinterpret_cast<const char*>(encoded),length);}WebPFree(encoded);
    const auto migrated=decoder.loadFile(original.string(),256,false);
    check(migrated && migrated->rgba==legacyPixels && fs::exists(desktopThumbnailPath(*source,256)),"Legacy thumbnail was not migrated");
    fs::remove_all(root/"cache/ballpaper/thumbnails");
    // Write a real original, generate a lossless standard thumbnail, then read
    // it with libpng independently of Ballpaper's cache reader.
    const auto real=root/"real.png";std::vector<std::uint8_t> pixels(1600*900*4,255);
    for(std::size_t i=0;i<pixels.size();i+=4){pixels[i]=i%251;pixels[i+1]=80;pixels[i+2]=20;pixels[i+3]=i%3?128:255;}
    check(stbi_write_png(real.c_str(),1600,900,4,pixels.data(),1600*4),"Cannot write original");
    source=desktopThumbnailSource(real);check(source.has_value(),"Cannot identify real image");
    const auto cold=decoder.loadFile(real.string(),256,false),warm=decoder.loadFile(real.string(),256,false);
    check(cold && warm && cold->rgba==warm->rgba,"Cold and warm desktop thumbnails differ");
    const auto target=desktopThumbnailPath(*source,256);
    png_image png{};png.version=PNG_IMAGE_VERSION;
    check(png_image_begin_read_from_file(&png,target.c_str()),"Shared output is not a readable PNG");png.format=PNG_FORMAT_RGBA;
    std::vector<std::uint8_t> actual(PNG_IMAGE_SIZE(png));
    check(png_image_finish_read(&png,nullptr,actual.data(),0,nullptr),"Shared PNG pixels are invalid");png_image_free(&png);
    check(actual==cold->rgba,"Shared PNG changed pixels or alpha");
    struct stat status{};check(stat(target.c_str(),&status)==0 && (status.st_mode&0777)==0600,"Shared thumbnail permissions are not private");
    check(stat(target.parent_path().c_str(),&status)==0 && (status.st_mode&0777)==0700,"Shared directory permissions are not private");
    check(!desktopThumbnailSource(target),"Thumbnail cache was recursively thumbnailed");
    const auto alias=root/"cache-alias.png";fs::create_symlink(target,alias);
    check(!desktopThumbnailSource(alias),"Cache symlink was recursively thumbnailed");
    check(decoder.loadFile(alias.string(),64,false).has_value(),"Cached PNG cannot be viewed directly");
    check(!fs::exists(root/"cache/ballpaper/thumbnails"),"Viewing a desktop thumbnail created a private thumbnail of it");
    // A source can change within the same second: our optional nanosecond stamp
    // prevents reusing our own stale entry, while foreign entries remain compatible.
    fs::last_write_time(real,fs::last_write_time(real)+std::chrono::nanoseconds(1));
    const auto changed=desktopThumbnailSource(real);check(changed && changed!=source,"Fixture timestamp did not change");
    check(!readDesktopThumbnail(*changed,256),"Same-second source change reused a stale entry");
    check(writeDesktopThumbnail(*source,256,*cold).failed,"Stale generation was published");
    // A larger request creates a larger tier only on demand; the base is retained.
    check(!fs::exists(desktopThumbnailPath(*changed,1024)),"Small request generated a large tier");
    const auto large=decoder.loadFile(real.string(),1024,false);
    check(large && large->width==1024 && fs::exists(desktopThumbnailPath(*changed,1024)),"Large request did not generate a sharp tier");
    check(fs::exists(target),"Larger preview removed the small cache");
    // Neither generation nor a budget-limited write may delete another app's cache.
    const auto foreign=target.parent_path()/"foreign.png";std::ofstream(foreign)<<"owned by another app";
    ThumbnailWriteBudget budget(1);
    check(writeDesktopThumbnail(*changed,1024,*large,&budget).full && budget.bytes()==0,"Write allowance exceeded");
    check(fs::exists(foreign),"Another application's cache was evicted");
    fs::remove_all(root);std::cout<<"desktop thumbnail checks passed\n";return 0;
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';fs::remove_all(root);return 1;}
}
