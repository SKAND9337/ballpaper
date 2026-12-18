#pragma once
#include "model.h"
#include <array>
#include <cstdint>
#include <functional>
#include <optional>

namespace ballpaper {
constexpr int facetHueBins=12,facetDark=12,facetGrey=13,facetLight=14,facetColourBins=15,facetGistCells=8;
struct FacetSignature {
  std::uint8_t colourBin=255;
  std::array<std::uint8_t,3> colour{};
  // Lab colour mix, coarse layout and edge density, so look-alike images sit close together.
  std::array<std::uint8_t,facetGistCells*facetGistCells*3> gist{};
  std::vector<std::string> keywords;
  bool valid=false;
};
FacetSignature facetSignature(const std::uint8_t* rgba,int width,int height);

enum class FacetFamily:std::uint8_t {Colour,Content,Tag};
enum class TagKind:std::uint8_t {User,Keyword,Folder,Series};
struct FacetGroup {
  FacetFamily family=FacetFamily::Colour;
  TagKind kind=TagKind::User;
  std::string name;
  std::array<std::uint8_t,3> colour{};
  std::size_t face=0;
  std::vector<std::size_t> members;
};
struct FacetSelection {
  std::optional<std::size_t> colour,content,tag;
  bool empty() const {return !colour && !content && !tag;}
  std::optional<std::size_t>& of(FacetFamily family){return family==FacetFamily::Colour?colour:family==FacetFamily::Content?content:tag;}
  const std::optional<std::size_t>& of(FacetFamily family) const {return family==FacetFamily::Colour?colour:family==FacetFamily::Content?content:tag;}
};
class FacetIndex {
public:
  std::vector<FacetGroup> groups;
  std::size_t itemCount=0;
  std::vector<std::size_t> family(FacetFamily value) const;
  std::vector<std::size_t> visible(const FacetSelection& selection) const;
  std::size_t count(std::size_t group,const FacetSelection& selection) const;
  bool matches(std::size_t item,const FacetSelection& selection) const;
  // Per item group of each single-valued family, and every tag group it carries.
  std::vector<std::optional<std::size_t>> colourOf,contentOf;
  std::vector<std::vector<std::size_t>> tagsOf;
};
using FacetPixels=std::function<std::optional<std::tuple<std::vector<std::uint8_t>,int,int>>(const Item&)>;
// Cached by path, size and mtime, so a warm library only reads one small file.
std::vector<FacetSignature> facetSignatures(const std::vector<Item>& items,const FacetPixels& pixels,const std::atomic_bool* alive=nullptr);
FacetIndex buildFacets(const std::vector<Item>& items,const fs::path& library,const std::vector<FacetSignature>& signatures,const Json& annotations);
std::string facetSeries(const std::string& stem);
}
