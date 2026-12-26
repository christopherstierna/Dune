#pragma once

#include <utility>

#include <Dune/GUI.hpp>

namespace dune::detail {
// Native objects hold weak references to this queue, never a GUIContext or an application model.
struct GUIActions {
  struct Request {
    GUIId id;
    GUIAction action;
  };
  std::vector<Request> requests;

  bool Send(const GUIElement &element, GUIAction action) {
    if (!element.id || !element.actions.Contains(action) || requests.size() >= 256) {
      return false;
    }
    requests.push_back({ element.id, action });
    WakeEventLoop();
    return true;
  }
};

struct GUIBridge {
  virtual ~GUIBridge() = default;
  virtual std::expected<void, Error> Publish(const GUIFrame &frame) = 0;
  virtual void Pump() {}
};

std::expected<std::unique_ptr<GUIBridge>, Error> OpenGUIBridge(Window &window,
                                                               const std::shared_ptr<GUIActions> &actions);
} // namespace dune::detail
