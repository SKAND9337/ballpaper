#pragma once
#include "gallery_layout.h"
#include "model.h"
#include "facets.h"
#include "layer_config.h"
#include "transition_config.h"
#include "scroll_input.h"
#include "render/scene/custom_draw_node.h"
#include "render/core/async_texture_cache.h"
#include <map>
#include <set>
#include <functional>
#include <memory>
#include <thread>
namespace ballpaper {
class Gallery {
public:
  explicit Gallery(AsyncTextureCache& cache):cache(cache){}
  ~Gallery();
  void setItems(std::vector<Item> items);
  void select(std::size_t index,bool animate=true);
  // Pointer focus changes the chosen image without moving the carousel.
  void focus(std::size_t index);
  std::size_t navigationTarget(int step) const;
  void setView(GalleryView value);
  void setSize(float width,float height,float angle,float scale=1);
  bool advance(float milliseconds);
  bool moving() const { return globe()?false:grid()?gridMotion.moving(gridTarget):motion.moving(target); }
  bool globe() const {return view==GalleryView::Globe && !preview;}
  std::size_t rotateGlobe(float horizontal,float vertical);
  std::size_t globeArrow(int x,int y,bool pressed);
  void releaseGlobeArrows(){globeArrows=0;}
  std::size_t zoomGlobe(int steps);
  // Sphere radius times zoom: sets tile size and drag speed even when the sphere itself keeps its size.
  float globeRadius() const;
  bool beginGlobeDrag(float x,float y);
  std::size_t dragGlobe(float x,float y);
  std::optional<std::size_t> endGlobeDrag(float x,float y);
  void cancelGlobeDrag(){globeDragging=false;}
  bool draggingGlobe() const {return globeDragging;}
  bool grid() const {return view==GalleryView::Wall || view==GalleryView::Hex;}
  std::size_t scroll(int rows);
  std::size_t browseWheel(int direction);
  std::optional<std::size_t> hit(float x,float y) const;
  std::pair<float,float> verticalBounds() const;
  void setHover(std::optional<std::size_t> value) { if(hovered==value)return;hovered=value;if(changed)changed(); }
  void draw(RenderBackend&,const CustomDrawContext&) const;
  std::size_t repeatTarget(int step) const;
  std::size_t stopRepeating();
  // Filter moons around the globe: colour on top, tags on the left, look-alike groups on the right.
  bool moonsShown() const {return globe() && facets && !facets->groups.empty();}
  std::optional<std::size_t> moonAt(float x,float y) const;
  bool overMoonArc(float x,float y) const;
  std::size_t toggleMoon(std::size_t group);
  std::size_t clearMoons();
  bool scrollMoonArc(float x,float y,float delta);
  bool beginMoonDrag(float x,float y);
  bool dragMoons(float x,float y);
  void endMoonDrag(){moonDragArc.reset();}
  void setMoonHover(std::optional<std::size_t> value){if(hoveredMoon==value)return;hoveredMoon=value;if(changed)changed();}
  GalleryView view=GalleryView::Slices;
  bool preview=false;
  bool selectionMode=false;
  std::set<std::string> checked;
  bool layer = false;
  bool allowOverflow = false; // A desktop picker can extend beyond its layout band.
  float displayAspect = 0;
  std::optional<LayoutStyle> style;
  int columns() const {return galleryColumns(view,width,style?&*style:nullptr,items.size());}
  int capacity() const {return galleryCapacity(view,width,height,style?&*style:nullptr,items.size());}
  bool ready() const;
  bool beginDeparture(float top, float screenHeight, TextureHandle texture);
  void setDepartureProgress(float progress, float expansion=-1);
  void cancelDeparture();
  // Drop resident previews when the owning page is hidden; keep navigation.
  void release();
  std::function<void()> changed;
private:
  struct Asset {
    ImageDecodeRequest request;
    AsyncTextureCache::ReadySubscription subscription;
    TextureHandle texture;
    bool failed=false;
  };
  AsyncTextureCache& cache;
  std::vector<Item> items;
  std::map<std::size_t,std::unique_ptr<Asset>> assets,fallback,base,faces;
  std::vector<std::size_t> baseOrder;
  std::shared_ptr<const FacetIndex> facets;
  FacetSelection facetSelection;
  // Item indices the filtered globe shows; empty means every item.
  std::vector<std::size_t> visible;
  std::array<MoonArcInput,3> moonArcs;
  std::optional<std::size_t> hoveredMoon;
  std::optional<int> moonDragArc;
  float moonDragLast=0;
  std::shared_ptr<std::atomic_bool> facetsAlive;
  std::jthread facetWorker;
  bool facetsStarted=false;
  std::size_t globeCount() const {return visible.empty()?items.size():visible.size();}
  std::size_t globePosition(std::size_t index) const;
  float globeFraction() const {return globe() && items.size()>=8?moonGlobeFraction(width,height):globeFractionAlone;}
  // Pinned to the unzoomed globe so zooming never nudges the moons; the zoomed globe stays inside their window.
  float moonRing() const {return std::min(width,height)*moonGlobeFraction(width,height);}
  bool globeMagnifies() const {return globe() && items.size()>=8;}
  float globeSphereRadius() const {return globeMagnifies()?std::max(1.F,std::min(width,height)*globeFraction()):globeRadius();}
  void startFacets();
  void stopFacets();
  void refreshMoons();
  void applyMoons();
  std::vector<Moon> moons() const;
  std::size_t baseNext=0,basePending=0;
  bool basePumping=false;
  const Asset* shown(std::size_t index) const;
  ImageDecodeRequest request(std::size_t index,int size) const;
  void prefetchBase();
  GlobePan globePan;
  float globeZoom=1;
  bool globeDragging=false,globeDragged=false;
  int globeArrows=0;
  float globeStartX=0,globeStartY=0,globeLastX=0,globeLastY=0;
  CarouselMotion motion,gridMotion;
  double gridTarget=0;
  bool preparing=false,prepareAgain=false;
  int layoutColumns=0,layoutRows=0;
  float scale=1;
  long long target=0;
  std::size_t selected=0;
  std::optional<std::size_t> hovered;
  float width=1,height=1,angle=0;
  std::vector<GalleryCard> departureCards;
  std::size_t departureSelection=0;
  float departureProgress=0,expansionProgress=0,departureTop=0,departureHeight=0;
  TextureHandle departureTexture;
  void ensureSelectionVisible(bool animate);
  double maxScroll() const;
  void prepare();
  std::vector<GalleryCard> layout() const;
};
class GalleryNode final : public CustomDrawNode {
public:
  explicit GalleryNode(Gallery& scene):scene(scene){}
  void draw(RenderBackend& backend,const CustomDrawContext& context) const override { scene.draw(backend,context); }
private: Gallery& scene;
};
}
