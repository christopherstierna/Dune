#pragma once

#include <Dune/GUI/Frame.hpp>

namespace dune {
/// @addtogroup GUI
/// @{

/// Pins have globally unique IDs. Only equal nonzero type keys can be connected.
struct GUIPin {
  GUIId id{}, type{};     ///< Application pin and data type.
  std::string_view label; ///< Borrowed pin name.
};

/// Application-owned node. Height follows its rows of pins.
struct GUINode {
  GUIId id{};                                  ///< Unique node key.
  std::string_view title;                      ///< Borrowed header.
  Point2f position{};                          ///< Top left in graph space.
  float width = 168;                           ///< Graph units, at least 64.
  std::span<const GUIPin> inputs{}, outputs{}; ///< Left and right pins.
  /// Node body in graph units, including its header and pin rows.
  [[nodiscard]] DUNE_GUI_API Rectf Bounds() const noexcept;
};

/// A directed edge proposed or supplied by the application.
struct GUILink {
  GUIId output{}, input{}; ///< Output and input pin IDs.
  bool operator==(const GUILink &) const = default;
};

/// View state owned by the application. Pan is measured in logical client units.
struct GUIViewport {
  Vector2f pan{}; ///< Offset of graph origin from canvas origin.
  float zoom = 1; ///< Logical units per graph unit in [0.25, 4].
  /// Map graph coordinates to client space.
  [[nodiscard]] Point2f ToClient(Rectf canvas, Point2f point) const noexcept {
    return Point2f{ canvas.x, canvas.y } + pan + point * zoom;
  }
  /// Map client coordinates back to graph space.
  [[nodiscard]] Point2f ToGraph(Rectf canvas, Point2f point) const noexcept {
    return (point - Point2f{ canvas.x, canvas.y } - pan) / zoom;
  }
};

/// A proposed replacement position. The application decides whether to apply it.
struct GUINodeMove {
  GUIId id{};         ///< Node key.
  Point2f position{}; ///< New graph coordinates.
};

/// Graph changes are proposals only. Selection is a complete replacement when engaged.
struct GUIGraphEdit {
  std::optional<std::vector<GUIId>> selection{};  ///< Selected node IDs.
  std::vector<GUINodeMove> moves{};               ///< One position per moved node. Key repeats accumulate.
  std::optional<GUILink> connect{}, disconnect{}; ///< Compatible proposed connection or removed link.
  std::vector<GUIId> remove{};                    ///< Nodes proposed for deletion.
  bool rejected{};                                ///< Incompatible or duplicate connection released.
};

/// Positions used by the canvas for hit testing, link endpoints and drawing.
/// Invalid pin indices or node dimensions throw std::invalid_argument.
[[nodiscard]] DUNE_GUI_API Point2f GUIPinPosition(const GUINode &node, bool output, std::size_t index);
/// @}
} // namespace dune
