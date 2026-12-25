#pragma once

#include <Dune/Renderer/Text.hpp>

namespace dune::detail {
// Bound native font metadata before copying it into the caller's snapshot.
struct FontCatalog {
  std::vector<SystemFont> fonts;
  std::size_t bytes{};

  std::expected<void, Error> Add(std::string_view family, std::string_view style);
};

std::expected<void, Error> EnumerateFonts(FontCatalog &catalog);
} // namespace dune::detail
