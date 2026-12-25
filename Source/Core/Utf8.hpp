#pragma once

#include <string_view>

namespace dune::detail {
inline bool ValidUtf8(std::string_view text, bool allowNull = true) noexcept {
  // Reject overlong sequences, UTF-16 surrogates, disallowed NUL and scalars above U+10FFFF.
  while (!text.empty()) {
    const auto first = static_cast<unsigned char>(text.front());
    text.remove_prefix(1);
    if ((!allowNull && first == 0) || (first >= 0x80 && first < 0xc2) || first > 0xf4) {
      return false;
    }
    if (first < 0x80) {
      continue;
    }

    const unsigned remaining = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
    if (text.size() < remaining) {
      return false;
    }
    const auto second = static_cast<unsigned char>(text.front());
    if ((first == 0xe0 && second < 0xa0) || (first == 0xed && second >= 0xa0) ||
        (first == 0xf0 && second < 0x90) || (first == 0xf4 && second >= 0x90)) {
      return false;
    }
    for (unsigned index = 0; index < remaining; ++index) {
      if ((text[index] & 0xc0) != 0x80) {
        return false;
      }
    }
    text.remove_prefix(remaining);
  }
  return true;
}
} // namespace dune::detail
