#pragma once
#include "transition.h"
namespace ballpaper {
// GL Transitions-style entry point: vec4 transition(vec2 uv), progress,
// getFromColor(uv), getToColor(uv), ratio and direction.
std::string customTransitionFragment(const std::string& source);
bool drawCustomTransition(const TransitionNode&,RenderBackend&,const CustomDrawContext&);
}
