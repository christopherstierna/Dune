#pragma once

#include <expected>
#include <string_view>

#include <Dune/Core/File.hpp>
#include <Dune/Window/Dialog.hpp>

namespace example {
// The note stays in the caller's hands until an explicit discard or a successful write.
inline std::expected<bool, dune::Error> CanClose(std::string_view note,
                                                 const dune::DialogSelection<dune::SaveDecision> &decision,
                                                 const auto &choosePath) {
  if (!decision) {
    return std::unexpected(decision.error());
  }
  if (!*decision) {
    return false;
  }
  if (**decision == dune::SaveDecision::Discard) {
    return true;
  }
  const auto path = choosePath();
  if (!path) {
    return std::unexpected(path.error());
  }
  if (!*path) {
    return false;
  }
  if (auto saved = dune::WriteText(**path, note, dune::WriteMode::Atomic); !saved) {
    return std::unexpected(saved.error());
  }
  return true;
}
} // namespace example
