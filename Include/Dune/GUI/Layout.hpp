#pragma once

#include <span>
#include <vector>

#include <Dune/Core/Geometry.hpp>
#include <Dune/GUI/Export.hpp>

namespace dune {
/// @addtogroup GUI
/// @{

/// Horizontal grows right, vertical grows down.
enum class GUIAxis { Horizontal, Vertical };
/// Allocate the measured extent, a constant length or a share of the remaining space.
enum class GUISizing { Intrinsic, Fixed, Flexible };
/// Cross-axis or anchor positioning inside the available space.
enum class GUIAlign { Start, Center, End, Stretch };

/// One child of a row or column. The bounds apply before outside margins.
struct GUITrack {
  GUISizing sizing = GUISizing::Flexible; ///< Distribution rule.
  float value = 1;                        ///< Fixed length or positive flexible weight.
  Size2f intrinsic{};                     ///< Measured content including padding.
  float minimum{};                        ///< Minimum along the layout axis.
  float maximum = 1e7f;                   ///< Maximum along the layout axis.
  GUIAlign align = GUIAlign::Stretch;     ///< Position on the cross axis.
  Size2f margin{};                        ///< Outside space per side.
};

/// Arrange up to 65,536 tracks. Flexible sizes share the remainder after minima.
/// Overflow keeps minimum sizes and must be clipped by the caller. Invalid metrics throw.
[[nodiscard]] DUNE_GUI_API std::vector<Rectf>
ArrangeGUI(Rectf bounds, GUIAxis axis, std::span<const GUITrack> tracks, float gap = 0, Size2f padding = {});
/// Place a child within a rectangle, shrinking to fit its inner bounds. Invalid metrics throw.
[[nodiscard]] DUNE_GUI_API Rectf AnchorGUI(Rectf bounds, Size2f size, GUIAlign horizontal, GUIAlign vertical,
                                           Size2f margin = {});

/// Half-open interval of rows intersecting the viewport.
struct GUIRange {
  std::size_t first{}, end{}; ///< First visible index and one past the last.
};

/// Constant-time virtualization for rows of equal positive height, including partially visible rows.
/// Invalid or nonfinite inputs give an empty range.
[[nodiscard]] DUNE_GUI_API GUIRange VisibleGUIRows(std::size_t count, float height, float offset,
                                                   float viewport) noexcept;
/// @}
} // namespace dune
