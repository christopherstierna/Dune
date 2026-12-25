#include <chrono>
#include <exception>
#include <iostream>

#include <Dune/Core/Animation.hpp>

int main() try {
  using namespace std::chrono_literals;
  // A marker moves across a rectangle's top edge, then eases back to its starting point.
  dune::Timeline<dune::Vector2f> path{ { { 0s, { 0, 20 }, dune::Easing::Smooth },
                                         { 1s, { 100, 20 }, dune::Easing::QuadraticOut },
                                         { 2s, { 0, 20 } } },
                                       true };

  for (int sample = 0; sample <= 8; ++sample) {
    const auto position = path.Value();
    std::cout << "t = " << sample * 250 << " ms, marker at (" << position.x << ", " << position.y << ")\n";
    path.Advance(250ms);
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
