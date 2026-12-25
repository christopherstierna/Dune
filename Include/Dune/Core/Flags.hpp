#pragma once

#include <type_traits>
#include <utility>

namespace dune {
/// @addtogroup Core
/// @{

/// Type-safe set for scoped enumerators whose underlying values are bit masks.
template <class E>
  requires std::is_scoped_enum_v<E>
class Flags {
public:
  /// The empty set.
  constexpr Flags() noexcept = default;
  /// Start with a single flag or a combination declared by the enum.
  constexpr Flags(E value) noexcept : bits(std::to_underlying(value)) {}

  /// True if every requested bit is set. The empty set is always contained.
  [[nodiscard]] constexpr bool Contains(Flags flags) const noexcept {
    return (bits & flags.bits) == flags.bits;
  }

  /// Add or remove all specified bits.
  constexpr Flags &Set(Flags flags, bool enabled = true) noexcept {
    if (enabled) {
      bits |= flags.bits;
    } else {
      bits &= ~flags.bits;
    }
    return *this;
  }

  /// Return the union without changing either set.
  [[nodiscard]] constexpr Flags operator|(Flags other) const noexcept {
    return Flags{ *this }.Set(other);
  }

  /// Return true if at least one bit is set.
  [[nodiscard]] explicit constexpr operator bool() const noexcept {
    return bits != 0;
  }
  /// Exact mask comparison.
  constexpr bool operator==(const Flags &) const noexcept = default;

private:
  std::underlying_type_t<E> bits{};
};
/// @}
} // namespace dune
