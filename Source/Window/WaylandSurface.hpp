#pragma once

#include <expected>
#include <span>

#include <Dune/Core/Color.hpp>
#include <Dune/Core/Error.hpp>
#include <Dune/Core/Geometry.hpp>
#include <Dune/Window/Export.hpp>
#include <Dune/Window/Native.hpp>

namespace dune::detail {
/// Copy RGBA into a compositor-owned presentation slot on the application thread.
/// The Window backend owns frame resources and the release callback's lifetime.
[[nodiscard]] DUNE_WINDOW_API std::expected<void, Error>
PresentWaylandSurface(wl_surface *surface, Size2u size, std::span<const Color> pixels);
} // namespace dune::detail
