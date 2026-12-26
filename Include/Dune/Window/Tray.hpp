#pragma once

#include <cstdint>
#include <expected>
#include <string_view>

#include <Dune/Window/Commands.hpp>

namespace dune {
/// @addtogroup Window
/// @{

/// Move-only native status item. Create, move and destroy on the window thread.
/// Keep at least one (possibly hidden) window alive and continue pumping events.
/// The last window's destruction removes all icons. An icon never owns a window.
class DUNE_WINDOW_API TrayIcon {
public:
  /// Register an icon with the current desktop service. Unsupported without a compatible host.
  /// Supply 1–256 pixels per axis in top-down straight RGBA and up to 127 bytes of UTF-8 tooltip
  /// without NUL. The icon and menu are copied. Menu leaves must name application commands.
  /// Recreate the icon to change its presentation. Activation checks current command state.
  [[nodiscard]] static std::expected<TrayIcon, Error> Create(const CommandIcon &icon,
                                                             std::string_view tooltip, const Menu &menu = {});
  /// Remove this icon, detach callbacks and discard pending clicks for its ID.
  ~TrayIcon();
  /// Transfer ownership, keeping the same ID.
  TrayIcon(TrayIcon &&other) noexcept;
  /// Remove the previously owned icon and transfer ownership.
  TrayIcon &operator=(TrayIcon &&other) noexcept;
  TrayIcon(const TrayIcon &) = delete;
  TrayIcon &operator=(const TrayIcon &) = delete;

  /// ID carried by EventTrayClick, zero after a move. IDs are never reassigned to another icon.
  [[nodiscard]] std::uint64_t Id() const noexcept;

private:
  explicit TrayIcon(std::uint64_t id);
  std::uint64_t id;
};
/// @}
} // namespace dune
