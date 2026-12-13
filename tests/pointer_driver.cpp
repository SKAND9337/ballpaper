// Persistent virtual mouse for isolated compositor tests. Never used by Ballpaper itself.
#include "virtual-pointer-client.h"
#include <wayland-client.h>
#include <algorithm>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <unistd.h>
struct Output { wl_output* object; std::string name; };
struct State { zwlr_virtual_pointer_manager_v1* manager = nullptr; wl_seat* seat = nullptr; std::vector<Output*> outputs; };
int main(int argc, char** argv) {
  if (argc != 2) return 2;
  auto* display = wl_display_connect(nullptr); if (!display) return 1;
  State state;
  auto* registry = wl_display_get_registry(display);
  const wl_registry_listener listener{
    [](void* data, wl_registry* registry, uint32_t id, const char* interface, uint32_t version) {
      auto& state = *static_cast<State*>(data);
      if (!std::strcmp(interface, zwlr_virtual_pointer_manager_v1_interface.name))
        state.manager = static_cast<zwlr_virtual_pointer_manager_v1*>(wl_registry_bind(registry, id, &zwlr_virtual_pointer_manager_v1_interface, std::min(version, 2U)));
      if (!std::strcmp(interface, wl_seat_interface.name) && !state.seat)
        state.seat = static_cast<wl_seat*>(wl_registry_bind(registry, id, &wl_seat_interface, 1));
      if (!std::strcmp(interface, wl_output_interface.name)) {
        auto* output = new Output{static_cast<wl_output*>(wl_registry_bind(registry, id, &wl_output_interface, std::min(version, 4U))), {}};
        static const wl_output_listener events{
          [](void*, wl_output*, int32_t, int32_t, int32_t, int32_t, int32_t, const char*, const char*, int32_t) {},
          [](void*, wl_output*, uint32_t, int32_t, int32_t, int32_t) {},
          [](void*, wl_output*) {}, [](void*, wl_output*, int32_t) {},
          [](void* data, wl_output*, const char* name) { static_cast<Output*>(data)->name = name; },
          [](void*, wl_output*, const char*) {}
        };
        wl_output_add_listener(output->object, &events, output); state.outputs.push_back(output);
      }
    }, [](void*, wl_registry*, uint32_t) {}
  };
  wl_registry_add_listener(registry, &listener, &state);
  wl_display_roundtrip(display); wl_display_roundtrip(display);
  wl_output* output = nullptr;
  for (auto* candidate : state.outputs) if (candidate->name == argv[1]) output = candidate->object;
  if (!state.manager || !output || zwlr_virtual_pointer_manager_v1_get_version(state.manager) < 2) return 1;
  auto* pointer = zwlr_virtual_pointer_manager_v1_create_virtual_pointer_with_output(state.manager, state.seat, output);
  wl_display_roundtrip(display); usleep(250000); wl_display_roundtrip(display);
  std::cout << "ready" << std::endl;
  uint32_t time = 1;
  for (std::string line; std::getline(std::cin, line);) {
    std::istringstream input(line); std::string command; input >> command;
    if (command == "quit") break;
    if (command == "move") {
      uint32_t x, y, w, h; if (!(input >> x >> y >> w >> h)) return 2;
      zwlr_virtual_pointer_v1_motion_absolute(pointer, time++, x, y, w, h);
    } else if (command == "down" || command == "up") {
      zwlr_virtual_pointer_v1_button(pointer, time++, 0x110, command == "down" ? WL_POINTER_BUTTON_STATE_PRESSED : WL_POINTER_BUTTON_STATE_RELEASED);
    } else if (command == "click" || command == "right-click") {
      const auto button=command=="right-click"?0x111:0x110;
      zwlr_virtual_pointer_v1_button(pointer, time++, button, WL_POINTER_BUTTON_STATE_PRESSED);
      zwlr_virtual_pointer_v1_frame(pointer);
      zwlr_virtual_pointer_v1_button(pointer, time++, button, WL_POINTER_BUTTON_STATE_RELEASED);
    } else if(command=="wheel") {
      int steps; if(!(input>>steps))return 2;
      zwlr_virtual_pointer_v1_axis_source(pointer,WL_POINTER_AXIS_SOURCE_WHEEL);
      zwlr_virtual_pointer_v1_axis_discrete(pointer,time++,WL_POINTER_AXIS_VERTICAL_SCROLL,wl_fixed_from_double(steps*15.0),steps);
    } else if(command=="smooth") {
      double amount;if(!(input>>amount))return 2;
      zwlr_virtual_pointer_v1_axis_source(pointer,WL_POINTER_AXIS_SOURCE_FINGER);
      zwlr_virtual_pointer_v1_axis(pointer,time++,WL_POINTER_AXIS_VERTICAL_SCROLL,wl_fixed_from_double(amount));
    } else return 2;
    zwlr_virtual_pointer_v1_frame(pointer); wl_display_roundtrip(display);
    std::cout << "ok" << std::endl;
  }
  zwlr_virtual_pointer_v1_destroy(pointer); wl_display_flush(display); wl_display_disconnect(display);
  for (auto* output : state.outputs) delete output;
}
