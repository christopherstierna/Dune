#pragma once

#include <span>
#include <string_view>

#include <Dune/GUI/Frame.hpp>

namespace dune {
/// @addtogroup GUI
/// @{

/// Center inserts a tab. Edges split the target group.
enum class GUIDockSide { Center, Left, Right, Top, Bottom };

/// Dock tree entry. A leaf has tabs. A split has two distinct zero-based child indices and no tabs.
struct GUIDockNode {
  std::vector<GUIId> tabs{};  ///< Ordered, unique application panel keys.
  GUIId active{};             ///< Selected tab. Zero for a split.
  GUIAxis axis{};             ///< Direction of a split.
  float ratio = .5f;          ///< First child's fraction in [0.05, 0.95].
  unsigned first{}, second{}; ///< Child indices, both zero for a leaf.
};

/// A floating panel remains inside its dock space.
struct GUIFloatingPanel {
  GUIId panel{};  ///< Application panel key.
  Rectf bounds{}; ///< Logical rectangle relative to the dock space.
};

/// Application-owned layout. The first node is the root. Empty layouts and floating-only layouts are valid.
struct GUIWorkspace {
  std::vector<GUIDockNode> nodes{};         ///< At most 511 nodes, 32 levels deep.
  std::vector<GUIFloatingPanel> floating{}; ///< Bottom to top. Up to 256 total panels.
};

/// Panel identity and visible name supplied each frame.
struct GUIPanel {
  GUIId id{};             ///< Stable key.
  std::string_view title; ///< Borrowed through DockSpace only.
};
/// A selected or floating panel ready for content submission.
struct GUIPanelPlacement {
  GUIId panel{};    ///< Application panel key.
  Rectf bounds{};   ///< Client area below the tab bar.
  unsigned layer{}; ///< Paint layer assigned by DockSpace.
};

/// Reset to one tab group in the supplied order. Reject zero or repeated keys and more than 256 panels.
[[nodiscard]] DUNE_GUI_API std::expected<GUIWorkspace, Error>
ResetGUIWorkspace(std::span<const GUIId> panels);
/// Move or insert a panel next to a different target panel. Index is the final tab position, clamped to
/// append. On failure the original workspace is unchanged. Target zero starts a new empty root.
[[nodiscard]] DUNE_GUI_API std::expected<void, Error> DockGUIPanel(GUIWorkspace &space, GUIId panel,
                                                                   GUIId target,
                                                                   GUIDockSide side = GUIDockSide::Center,
                                                                   unsigned index = 256);
/// Detach or insert an independent panel at finite, positive-sized bounds. Raises an existing float.
[[nodiscard]] DUNE_GUI_API std::expected<void, Error> FloatGUIPanel(GUIWorkspace &space, GUIId panel,
                                                                    Rectf bounds);
/// Validate and encode a versioned, bounded text snapshot without an optional data format dependency.
[[nodiscard]] DUNE_GUI_API std::expected<std::string, Error> SaveGUIWorkspace(const GUIWorkspace &space);
/// Validate the entire snapshot (up to 64 KiB), prune missing panels, add new panels and fit floats to size.
/// Reject cycles, unreachable nodes, repeated IDs and invalid extents before building the result.
[[nodiscard]] DUNE_GUI_API std::expected<GUIWorkspace, Error>
RestoreGUIWorkspace(std::string_view snapshot, std::span<const GUIId> panels, Size2f size);
/// @}
} // namespace dune
