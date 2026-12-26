# Workspace · Dune GUI

[API index](../README.md) · [GUI guide](../../Modules/GUI.md) · [GUI/Showcase example](../../../Examples/GUI/Showcase.cpp)

Link `Dune::GUI` and include [`<Dune/GUI/Workspace.hpp>`](../../../Include/Dune/GUI/Workspace.hpp). Use one context per window. Submit each visible control once per frame on the main thread. Bounds use logical client units. Layout and event replay work without Renderer or a display.

## GUIDockSide

```cpp
enum class GUIDockSide
```

Center inserts a tab. Edges split the target group.

`Center` · `Left` · `Right` · `Top` · `Bottom`

## GUIDockNode

```cpp
struct GUIDockNode
```

Dock tree entry. A leaf has tabs. A split has two distinct zero-based child indices and no tabs.

| Member | Contract |
| --- | --- |
| `std::vector<GUIId> tabs{}` | Ordered, unique application panel keys. |
| `GUIId active{}` | Selected tab. Zero for a split. |
| `GUIAxis axis{}` | Direction of a split. |
| `float ratio = .5f` | First child's fraction in [0.05, 0.95]. |
| `unsigned first{}, second{}` | Child indices, both zero for a leaf. |

## GUIFloatingPanel

```cpp
struct GUIFloatingPanel
```

A floating panel remains inside its dock space.

| Member | Contract |
| --- | --- |
| `GUIId panel{}` | Application panel key. |
| `Rectf bounds{}` | Logical rectangle relative to the dock space. |

## GUIWorkspace

See [saving a workspace](../../Modules/GUI.md#docking-and-persistence) and [workspace tests](../../../Tests/GUIWorkspace.cpp).

```cpp
struct GUIWorkspace
```

Application-owned layout. The first node is the root. Empty layouts and floating-only layouts are valid.

| Member | Contract |
| --- | --- |
| `std::vector<GUIDockNode> nodes{}` | At most 511 nodes, 32 levels deep. |
| `std::vector<GUIFloatingPanel> floating{}` | Bottom to top. Up to 256 total panels. |

## GUIPanel

```cpp
struct GUIPanel
```

Panel identity and visible name supplied each frame.

| Member | Contract |
| --- | --- |
| `GUIId id{}` | Stable key. |
| `std::string_view title` | Borrowed through DockSpace only. |

## GUIPanelPlacement

```cpp
struct GUIPanelPlacement
```

A selected or floating panel ready for content submission.

| Member | Contract |
| --- | --- |
| `GUIId panel{}` | Application panel key. |
| `Rectf bounds{}` | Client area below the tab bar. |
| `unsigned layer{}` | Paint layer assigned by DockSpace. |

## ResetGUIWorkspace

```cpp
std::expected<GUIWorkspace, Error> ResetGUIWorkspace(std::span<const GUIId> panels)
```

Reset to one tab group in the supplied order. Reject zero or repeated keys and more than 256 panels.

## DockGUIPanel

```cpp
std::expected<void, Error> DockGUIPanel(GUIWorkspace &space, GUIId panel, GUIId target, GUIDockSide side = GUIDockSide::Center, unsigned index = 256)
```

Move or insert a panel next to a different target panel. Index is the final tab position, clamped to append. On failure the original workspace is unchanged. Target zero starts a new empty root.

## FloatGUIPanel

```cpp
std::expected<void, Error> FloatGUIPanel(GUIWorkspace &space, GUIId panel, Rectf bounds)
```

Detach or insert an independent panel at finite, positive-sized bounds. Raises an existing float.

## SaveGUIWorkspace

```cpp
std::expected<std::string, Error> SaveGUIWorkspace(const GUIWorkspace &space)
```

Validate and encode a versioned, bounded text snapshot without an optional data format dependency.

## RestoreGUIWorkspace

```cpp
std::expected<GUIWorkspace, Error> RestoreGUIWorkspace(std::string_view snapshot, std::span<const GUIId> panels, Size2f size)
```

Validate the entire snapshot (up to 64 KiB), prune missing panels, add new panels and fit floats to size. Reject cycles, unreachable nodes, repeated IDs and invalid extents before building the result.
