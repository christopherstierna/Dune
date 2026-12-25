#include <iostream>
#include <string_view>

#include <Dune/Core.hpp>

int main(int argc, char **argv) {
  const auto folder = dune::ApplicationDirectory(dune::ApplicationFolder::Configuration, "DuneExample");
  if (!folder) {
    std::cerr << folder.error().Message() << '\n';
    return 1;
  }
  const auto path = *folder / "Settings.txt";
  std::cout << path << '\n';
  if (argc != 2 || std::string_view{ argv[1] } != "--save") {
    return 0;
  }
  std::error_code error;
  std::filesystem::create_directories(*folder, error);
  if (error) {
    std::cerr << error.message() << '\n';
    return 1;
  }
  if (const auto saved = dune::WriteText(path, "theme=light\n", dune::WriteMode::Atomic); !saved) {
    std::cerr << saved.error().Message() << '\n';
    return 1;
  }
  const auto text = dune::ReadText(path, 4096);
  if (!text) {
    std::cerr << text.error().Message() << '\n';
    return 1;
  }
  std::cout << *text;
}
