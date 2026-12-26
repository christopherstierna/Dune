#pragma once

#include <Dune/GUI/Workspace.hpp>

namespace dune::detail {
/// Validate even caller-constructed layouts before recursive traversal.
bool ValidWorkspace(const GUIWorkspace &space) noexcept;
} // namespace dune::detail
