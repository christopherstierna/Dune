#include <charconv>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>

#include <Dune/Renderer.hpp>
#include <Dune/Window.hpp>

namespace {
using namespace dune;

template <class T> T Number(std::string_view text) {
  T value{};
  const auto end = text.data() + text.size();
  const auto parsed = std::from_chars(text.data(), end, value);
  if (parsed.ec != std::errc{} || parsed.ptr != end) {
    throw std::invalid_argument("Invalid face number or variation coordinate");
  }
  return value;
}

void Sample(TextStyle style, const char *output) {
  style.pixelSize = 44;
  style.width = 720;
  style.height = 192;
  style.alignment = TextAlignment::Center;
  style.verticalAlignment = VerticalTextAlignment::Center;
  const auto layout = LayoutText("Dune   AV   office   0123\ncafé • العربية", style);
  if (!layout) {
    throw std::runtime_error(layout.error().Message());
  }
  std::cout << "Face " << style.faceIndex + 1 << " of " << layout->FaceCount() << " with "
            << layout->Glyphs().size() << " shaped glyphs, ascent " << layout->Metrics().ascent << " px\n";
  for (const auto &axis : layout->Axes()) {
    std::cout << axis.Tag() << "  " << axis.minimum << " to " << axis.maximum << ", default "
              << axis.defaultValue << '\n';
  }
  if (output) {
    auto image = layout->Rasterize({ .outlineWidth = 2,
                                     .outlineColor = { 25, 33, 63 },
                                     .shadowOffset = { 3, 4 },
                                     .shadowBlur = 4,
                                     .shadowColor = { 26, 38, 77, 160 } });
    if (!image) {
      throw std::runtime_error(image.error().Message());
    }
    if (auto result = SaveQoi(*image, output); !result) {
      throw std::runtime_error(result.error().Message());
    }
  }
}

void Installed(const SystemFont &font, const char *output) {
  std::cout << font.family << " / " << font.style << '\n';
  Sample({ .fontName = font.family, .fontFace = font.style }, output);
}
} // namespace

int main(int argc, char **argv) try {
  using namespace dune;
  const std::string_view command = argc > 1 ? argv[1] : "";
  if (argc == 1) {
    Sample({}, nullptr);
    return 0;
  }
  if (command == "--pick" && argc <= 3) {
    Window owner{ "Choose a font", 480, 200 };
    auto choice = PickFont(owner);
    if (!choice) {
      throw std::runtime_error(choice.error().Message());
    }
    if (*choice) {
      Installed(**choice, argv[2]);
    }
    return 0;
  }
  if ((command == "--list" && argc == 2) || (command == "--system" && argc >= 3 && argc <= 5)) {
    auto fonts = SystemFonts();
    if (!fonts) {
      throw std::runtime_error(fonts.error().Message());
    }
    if (command == "--list") {
      for (const auto &font : *fonts) {
        std::cout << font.family << " / " << font.style << '\n';
      }
      return 0;
    }
    const auto font = FindSystemFont(*fonts, argv[2], argc > 3 ? argv[3] : "");
    if (!font) {
      throw std::runtime_error("No matching face. Try --list.");
    }
    Installed(*font, argc > 4 ? argv[4] : nullptr);
    return 0;
  }
  if (command.starts_with("--") || argc > 5) {
    std::cerr
        << "Usage: DuneRendererFont [--list | --pick [sample.qoi] | --system family [style [sample.qoi]]\n"
           "                         | font-file [face-number [axis=value [sample.qoi]]]]\n";
    return 2;
  }

  // A private font can be read from memory without installing it.
  std::ifstream input(argv[1], std::ios::binary | std::ios::ate);
  const std::streamoff length = input.tellg();
  if (length <= 0 || length > 32 * 1024 * 1024) {
    throw std::runtime_error("Expected a readable font of at most 32 MiB");
  }
  std::vector<std::byte> bytes(static_cast<std::size_t>(length));
  input.seekg(0);
  if (!input.read(reinterpret_cast<char *>(bytes.data()), length)) {
    throw std::runtime_error("Incomplete font data");
  }
  TextStyle style{ .fontData = bytes };
  if (argc > 2) {
    style.faceIndex = Number<unsigned>(argv[2]);
  }
  FontVariation variation{};
  if (argc > 3) {
    const std::string_view option = argv[3];
    if (option.size() <= 5 || option[4] != '=') {
      throw std::invalid_argument("Use a four-letter axis and coordinate, for example wght=600");
    }
    variation = { option.substr(0, 4), Number<float>(option.substr(5)) };
    style.variations = { &variation, 1 };
  }
  Sample(style, argc > 4 ? argv[4] : nullptr);
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
