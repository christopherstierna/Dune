#pragma once

#include "../Core/Utf8.hpp"

namespace dune::detail {
inline bool ValidText(std::string_view text) {
  return ValidUtf8(text, false);
}
} // namespace dune::detail
