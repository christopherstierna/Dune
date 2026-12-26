#include "Accessibility.hpp"

#include "State.hpp"

namespace dune {
namespace {
std::unordered_set<WindowId> &Attached() {
  static std::unordered_set<WindowId> attached;
  return attached;
}
} // namespace

struct GUIAccessibility::Data {
  WindowId window{};
  std::shared_ptr<detail::GUIActions> actions = std::make_shared<detail::GUIActions>();
  std::unique_ptr<detail::GUIBridge> bridge;
  ~Data() {
    if (window) {
      Attached().erase(window);
    }
  }
};

GUIAccessibility::GUIAccessibility(std::unique_ptr<Data> data) : data(std::move(data)) {}
GUIAccessibility::~GUIAccessibility() = default;
GUIAccessibility::GUIAccessibility(GUIAccessibility &&) noexcept = default;
GUIAccessibility &GUIAccessibility::operator=(GUIAccessibility &&) noexcept = default;
std::expected<GUIAccessibility, Error> GUIAccessibility::Create(Window &window) {
  if (!window.IsOpen() || Attached().contains(window.Id())) {
    return std::unexpected(
        Error{ ErrorCode::InvalidState, "Expected an open window without a GUI accessibility bridge" });
  }
  auto data = std::make_unique<Data>();
  auto bridge = detail::OpenGUIBridge(window, data->actions);
  if (!bridge) {
    return std::unexpected(bridge.error());
  }
  data->bridge = std::move(*bridge);
  data->window = window.Id();
  Attached().insert(data->window);
  return GUIAccessibility{ std::move(data) };
}
std::expected<void, Error> GUIAccessibility::Publish(const GUIFrame &frame) {
  if (!data || data->window != frame.window || !(frame.scale > 0 && frame.scale <= 16)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid GUI accessibility window or scale" });
  }
  if (frame.elements.size() > 65536) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Too many GUI accessibility elements" });
  }
  for (const auto &item : frame.elements) {
    if (item.name.size() > detail::TextLimit || item.value.size() > detail::TextLimit ||
        !detail::ValidUtf8(item.name, false) || !detail::ValidUtf8(item.value, false) ||
        !detail::Valid(item.bounds) || (item.role == GUIRole::Password && !item.value.empty())) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid GUI accessibility element" });
    }
  }
  return data->bridge->Publish(frame);
}
std::size_t GUIAccessibility::Dispatch(GUIContext &context) {
  if (!data || context.state->active || context.state->input.window != data->window) {
    return 0;
  }
  data->bridge->Pump();
  std::size_t count = 0;
  for (const auto &request : data->actions->requests) {
    count += context.Perform(request.id, request.action);
  }
  data->actions->requests.clear();
  return count;
}

#ifdef DUNE_GUI_NO_ACCESSIBILITY
std::expected<std::unique_ptr<detail::GUIBridge>, Error>
detail::OpenGUIBridge(Window &, const std::shared_ptr<GUIActions> &) {
  return std::unexpected(
      Error{ ErrorCode::Unsupported, "GUI accessibility needs an AT-SPI session and GIO" });
}
#endif
} // namespace dune
