#pragma once

#include "Commands.hpp"

#include <Dune/Window/Tray.hpp>

namespace dune::detail {
struct TrayPeer {
  explicit TrayPeer(std::uint64_t id) : id(id) {}
  virtual ~TrayPeer() = default;
  TrayPeer(const TrayPeer &) = delete;
  TrayPeer &operator=(const TrayPeer &) = delete;

  // Return true for a desktop service with a separate pump.
  virtual bool Pump() {
    return false;
  }
  const std::uint64_t id;
};

std::expected<std::unique_ptr<TrayPeer>, Error> RegisterTray(std::uint64_t id, const CommandIcon &icon,
                                                             std::string_view tooltip, const Menu &menu);
void ReleaseTrayIcons() noexcept;
void DiscardTrayClicks(std::uint64_t id);
bool PumpTray();
} // namespace dune::detail
