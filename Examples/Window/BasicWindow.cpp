#include <exception>
#include <iostream>

#include <Dune/Dune.hpp>

int main() try {
  dune::Window window{ "Dune", 800, 500 };
  while (auto event = dune::WaitEvent()) {
    if (event.IsType<dune::EventWindowCloseRequest>() || event.IsType<dune::EventQuit>()) {
      break;
    }
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
