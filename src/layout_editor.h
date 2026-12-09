#pragma once
#include "layer_config.h"
#include "gallery_layout.h"
#include "render/scene/custom_draw_node.h"
namespace ballpaper {
enum class PlacementTool { Move, Aim, Height, Cards, Angle, Ring };
struct PlacementRect { float x, y, width, height; };
LayoutStyle editorStyle(const LayerConfig&, int index);
PlacementRect editorBand(const LayerConfig&, int index);
void placeLayout(LayerConfig&, int index, PlacementTool, float x, float y, float displayWidth=1920, float displayHeight=1080);
std::string_view layoutDescription(int index);
std::string_view placementHelp(int index, PlacementTool);
std::string_view settingHelp(std::string_view label);
// The miniature uses the production layout geometry in display coordinates.
class LayoutDiagramNode final : public CustomDrawNode {
public:
  LayerConfig config;
  int index = 0;
  float displayWidth = 1920, displayHeight = 1080;
  bool guides = false;
  PlacementTool tool = PlacementTool::Move;
  void draw(RenderBackend&, const CustomDrawContext&) const override;
};
}
