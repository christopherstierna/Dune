#include "Peer.hpp"
#include "Placement.hpp"

namespace dune {
namespace {
auto InvalidPlacement() {
  return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid window placement or monitor geometry" });
}

auto NoDisplay() {
  return std::unexpected(Error{ ErrorCode::Platform, "No active display with usable bounds" });
}
} // namespace

std::string_view WindowBackendName() noexcept {
  return DUNE_WINDOW_BACKEND_NAME;
}

WindowState Window::State() const {
  return peer->ObserveState();
}

detail::Status detail::WindowPeer::Attach(WindowPeer *next) {
  if (!Capabilities().parent) {
    return Unsupported("Transient parent");
  }
  for (auto *ancestor = next; ancestor; ancestor = ancestor->parent) {
    if (ancestor == this) {
      return std::unexpected(Error{ ErrorCode::InvalidArgument, "Window parenting would create a cycle" });
    }
  }
  if (next == parent) {
    return {};
  }
  if (next) {
    next->children.reserve(next->children.size() + 1);
  }
  if (!ChangeParent(next)) {
    return PlatformError("Cannot change the transient parent");
  }
  if (parent) {
    std::erase(parent->children, this);
  }
  parent = next;
  if (parent) {
    parent->children.push_back(this);
  }
  return {};
}

void detail::WindowPeer::DetachFamily() noexcept {
  if (parent) {
    ChangeParent(nullptr);
    std::erase(parent->children, this);
    parent = nullptr;
  }
  for (auto *child : children) {
    child->ChangeParent(nullptr);
    child->parent = nullptr;
  }
  children.clear();
}

detail::Status Window::SetParent(const Window *parent) {
  if (parent && !parent->IsOpen()) {
    return std::unexpected(Error{ ErrorCode::InvalidState, "Parent must be a live window" });
  }
  return peer->Attach(parent ? parent->peer.get() : nullptr);
}

std::optional<WindowId> Window::Parent() const {
  return peer->parent ? std::optional{ peer->parent->id } : std::nullopt;
}

detail::Status Window::SetAspectRatio(std::optional<Size2u> ratio) {
  if (ratio && (!ratio->x || !ratio->y || ratio->x > 32767 || ratio->y > 32767)) {
    return std::unexpected(
        Error{ ErrorCode::InvalidArgument, "Aspect ratio components must be in [1,32767]" });
  }
  if (!Capabilities().aspectRatio) {
    return detail::Unsupported("Aspect ratio constraints");
  }
  return peer->SetAspect(ratio);
}

detail::Status Window::Center(const Monitor &monitor) {
  if (!detail::ValidDesktop(monitor.bounds)) {
    return InvalidPlacement();
  }
  const auto frame = peer->FrameBounds();
  if (!frame) {
    return std::unexpected(frame.error());
  }
  const auto origin = detail::FitOrigin(monitor.bounds, *frame);
  if (auto result = SetPosition(origin); !result) {
    return result;
  }
  // Moving across monitors can synchronously resize the frame on a DPI change.
  const auto moved = peer->FrameBounds();
  if (!moved) {
    return std::unexpected(moved.error());
  }
  const auto adjusted = detail::FitOrigin(monitor.bounds, *moved);
  if (adjusted != origin) {
    return SetPosition(adjusted);
  }
  return {};
}

std::expected<WindowPlacement, Error> Window::Placement() const {
  if (!Capabilities().placement) {
    return detail::Unsupported("Window placement");
  }
  const auto state = State();
  if (IsExclusiveFullscreen() || state.minimized.value_or(false)) {
    return std::unexpected(
        Error{ ErrorCode::InvalidState, "Capture placement before minimizing or switching mode" });
  }
  auto frame = peer->FrameBounds();
  if (!frame) {
    return std::unexpected(frame.error());
  }
  auto displays = Monitors();
  if (!displays) {
    return std::unexpected(displays.error());
  }
  const auto *monitor = detail::FindMonitor(*displays, *frame);
  if (!monitor) {
    return NoDisplay();
  }
  return WindowPlacement{ { frame->x, frame->y }, Size(),         monitor->name,
                          monitor->bounds,        ContentScale(), state.maximized.value_or(false) };
}

detail::Status Window::RestorePlacement(const WindowPlacement &placement) {
  const auto size = placement.size;
  if (!detail::ValidDesktop(placement.bounds) || !size.x || !size.y || size.x > 32767 || size.y > 32767 ||
      !(placement.scale > 0) || !std::isfinite(placement.scale) || !detail::ValidText(placement.monitor)) {
    return InvalidPlacement();
  }
  if (!Capabilities().placement) {
    return detail::Unsupported("Window placement");
  }
  if (IsExclusiveFullscreen()) {
    return std::unexpected(
        Error{ ErrorCode::InvalidState, "Leave exclusive fullscreen before restoring placement" });
  }
  auto displays = Monitors();
  if (!displays) {
    return std::unexpected(displays.error());
  }
  const auto *target = detail::FindMonitor(*displays, {});
  if (!target) {
    return NoDisplay();
  }
  bool found = false;
  for (const auto &display : *displays) {
    if (display.name == placement.monitor && detail::ValidDesktop(display.bounds)) {
      target = &display;
      found = true;
      if (display.bounds == placement.bounds) {
        break;
      }
    }
  }
  const auto state = State();
  if (state.minimized.value_or(false) || state.maximized.value_or(false)) {
    if (auto result = Request(WindowAction::Restore); !result) {
      return result;
    }
  }
  // Move first so Win32 can apply the new monitor's DPI before converting client units.
  if (auto result = SetPosition(detail::FitOrigin(target->bounds, {}, found ? &placement : nullptr));
      !result) {
    return result;
  }
  if (auto result = SetSize(size); !result) {
    return result;
  }
  const auto frame = peer->FrameBoundsAfterResize(size);
  if (!frame) {
    return std::unexpected(frame.error());
  }
  if (auto result = SetPosition(detail::FitOrigin(target->bounds, *frame, found ? &placement : nullptr));
      !result) {
    return result;
  }
  if (placement.maximized) {
    return Request(WindowAction::Maximize);
  }
  return {};
}
} // namespace dune
