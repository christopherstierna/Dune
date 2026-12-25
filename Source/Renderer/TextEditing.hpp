#pragma once

#include <limits>

#include <Dune/Renderer/Text.hpp>

namespace dune::detail {
/// UTF-16 index to UTF-8 byte map. A surrogate pair repeats its first byte.
struct TextIndices {
  explicit TextIndices(std::string_view text);
  [[nodiscard]] std::optional<std::size_t> ToUtf16(std::size_t offset) const;
  [[nodiscard]] std::optional<std::size_t> ToUtf8(std::size_t index) const;

  std::vector<unsigned> bytes;
};

// Collect logical leading and trailing edges from the native shaper. A single
// grapheme boundary can have two positions, on different lines or bidi runs.
struct TextGeometry {
  static constexpr float Missing = std::numeric_limits<float>::quiet_NaN();

  struct Boundary {
    unsigned byte;
    float before = Missing, after = Missing;
    unsigned previousStop{}, nextStop{}; // One-based indices, zero for an absent edge.
  };
  struct Stop {
    float x;
    unsigned byte;
    bool upstream;
  };
  std::vector<Boundary> boundaries;
  std::vector<TextLine> lines;
  std::vector<Stop> stops;
  std::vector<std::size_t> firstStop; // Each line's range ends at the next entry.

  explicit TextGeometry(std::string_view text);
  void Line(std::size_t start, float origin, float top, float height, float baseline);
  void Edge(std::size_t offset, bool upstream, float x);
  void Finish(std::string_view text);
  [[nodiscard]] std::size_t Index(std::size_t offset) const;
  [[nodiscard]] std::optional<std::size_t> Find(TextCaret caret) const;
  [[nodiscard]] std::size_t Row(std::size_t stop) const;
};
} // namespace dune::detail
