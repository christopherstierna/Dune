#pragma once

#include <Dune/GUI/Frame.hpp>

namespace dune {
class Window;
class GUIContext;
/// @addtogroup GUI
/// @{

/// Optional native accessibility bridge. Keep on the main thread and destroy before the owning window.
/// Native callbacks queue actions by stable ID. They never hold a reference to application documents.
class DUNE_GUI_API GUIAccessibility {
public:
  /// Attach one bridge to a live window, or report Unsupported if the service is absent.
  [[nodiscard]] static std::expected<GUIAccessibility, Error> Create(Window &window);
  ~GUIAccessibility();
  GUIAccessibility(GUIAccessibility &&) noexcept;
  GUIAccessibility &operator=(GUIAccessibility &&) noexcept;
  GUIAccessibility(const GUIAccessibility &) = delete;
  GUIAccessibility &operator=(const GUIAccessibility &) = delete;
  /// Replace the exposed snapshot after EndFrame. Reject another window's frame.
  [[nodiscard]] std::expected<void, Error> Publish(const GUIFrame &frame);
  /// Forward queued assistive actions before the next BeginFrame. Return the number accepted.
  std::size_t Dispatch(GUIContext &context);

private:
  struct Data;
  explicit GUIAccessibility(std::unique_ptr<Data> data);
  std::unique_ptr<Data> data;
};
/// @}
} // namespace dune
