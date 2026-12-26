#include "Tray.hpp"

#include <algorithm>
#include <utility>

namespace dune {
namespace {
// IDs outlive individual event loops. Native peers do not.
auto &Icons() {
  static std::vector<std::unique_ptr<detail::TrayPeer>> icons;
  return icons;
}

void Remove(std::uint64_t id) noexcept {
  if (id && detail::IsWindowThread()) {
    std::erase_if(Icons(), [id](const auto &icon) { return icon->id == id; });
    detail::DiscardTrayClicks(id);
  }
}
} // namespace

namespace detail {
void ReleaseTrayIcons() noexcept {
  Icons().clear();
}

bool PumpTray() {
  bool active = false;
  for (const auto &icon : Icons()) {
    active |= icon->Pump();
  }
  return active;
}
} // namespace detail

std::expected<TrayIcon, Error> TrayIcon::Create(const CommandIcon &icon, std::string_view tooltip,
                                                const Menu &menu) {
  const auto size = icon.size;
  if (!size.x || !size.y || size.x > 256 || size.y > 256 || icon.pixels.size() != size.x * size.y) {
    return std::unexpected(
        Error{ ErrorCode::InvalidArgument, "Invalid tray icon dimensions or pixel count" });
  }
  if (tooltip.size() > 127 || !detail::ValidText(tooltip)) {
    return std::unexpected(
        Error{ ErrorCode::InvalidArgument, "Expected up to 127 UTF-8 bytes for the tray tooltip" });
  }
  if (!detail::IsWindowThread()) {
    return std::unexpected(
        Error{ ErrorCode::InvalidState, "Tray icons require the window thread and a live window" });
  }
  if (auto status = detail::ValidateMenu(menu); !status) {
    return std::unexpected(status.error());
  }
  static std::uint64_t nextId = 1;
  const auto id = nextId++;
  auto peer = detail::RegisterTray(id, icon, tooltip, menu);
  if (!peer) {
    return std::unexpected(peer.error());
  }
  Icons().push_back(std::move(*peer));
  return TrayIcon{ id };
}

TrayIcon::TrayIcon(std::uint64_t id) : id(id) {}
TrayIcon::~TrayIcon() {
  Remove(id);
}
TrayIcon::TrayIcon(TrayIcon &&other) noexcept : id(std::exchange(other.id, 0)) {}
TrayIcon &TrayIcon::operator=(TrayIcon &&other) noexcept {
  if (this != &other) {
    Remove(id);
    id = std::exchange(other.id, 0);
  }
  return *this;
}
std::uint64_t TrayIcon::Id() const noexcept {
  return id;
}
} // namespace dune
