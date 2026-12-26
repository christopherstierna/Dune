#include <array>
#include <iostream>

#include <Dune/GUI.hpp>

int main() {
  using namespace dune;
  GUIContext ui;
  bool enabled = false;
  std::array events{ Event{ 1, EventMouseButton{ MouseButton::Left, true, { 12, 12 } } },
                     Event{ 1, EventMouseButton{ MouseButton::Left, false, { 12, 12 } } } };
  ui.BeginFrame({ .size = { 320, 120 }, .window = 1, .events = events });
  if (ui.Checkbox("Show grid", enabled)) {
    std::cout << "Grid changed\n";
  }
  auto frame = ui.EndFrame();
  std::cout << frame.elements.front().name << " = " << frame.elements.front().value << '\n';
  return enabled && frame.consumed[0] && frame.consumed[1] ? 0 : 1;
}
