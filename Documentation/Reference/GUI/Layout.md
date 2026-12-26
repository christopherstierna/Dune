# Layout · Dune GUI

[API index](../README.md) · [GUI guide](../../Modules/GUI.md) · [GUI/Settings example](../../../Examples/GUI/Settings.cpp)

Link `Dune::GUI` and include [`<Dune/GUI/Layout.hpp>`](../../../Include/Dune/GUI/Layout.hpp). Use one context per window. Submit each visible control once per frame on the main thread. Bounds use logical client units. Layout and event replay work without Renderer or a display.

## GUIAxis

```cpp
enum class GUIAxis
```

Horizontal grows right, vertical grows down.

`Horizontal` · `Vertical`

## GUISizing

```cpp
enum class GUISizing
```

Allocate the measured extent, a constant length or a share of the remaining space.

`Intrinsic` · `Fixed` · `Flexible`

## GUIAlign

```cpp
enum class GUIAlign
```

Cross-axis or anchor positioning inside the available space.

`Start` · `Center` · `End` · `Stretch`

## GUITrack

```cpp
struct GUITrack
```

One child of a row or column. The bounds apply before outside margins.

| Member | Contract |
| --- | --- |
| `GUISizing sizing = GUISizing::Flexible` | Distribution rule. |
| `float value = 1` | Fixed length or positive flexible weight. |
| `Size2f intrinsic{}` | Measured content including padding. |
| `float minimum{}` | Minimum along the layout axis. |
| `float maximum = 1e7f` | Maximum along the layout axis. |
| `GUIAlign align = GUIAlign::Stretch` | Position on the cross axis. |
| `Size2f margin{}` | Outside space per side. |

## ArrangeGUI

```cpp
std::vector<Rectf> ArrangeGUI(Rectf bounds, GUIAxis axis, std::span<const GUITrack> tracks, float gap = 0, Size2f padding = {})
```

Arrange up to 65,536 tracks. Flexible sizes share the remainder after minima. Overflow keeps minimum sizes and must be clipped by the caller. Invalid metrics throw.

## AnchorGUI

```cpp
Rectf AnchorGUI(Rectf bounds, Size2f size, GUIAlign horizontal, GUIAlign vertical, Size2f margin = {})
```

Place a child within a rectangle, shrinking to fit its inner bounds. Invalid metrics throw.

## GUIRange

```cpp
struct GUIRange
```

Half-open interval of rows intersecting the viewport.

| Member | Contract |
| --- | --- |
| `std::size_t first{}, end{}` | First visible index and one past the last. |

## VisibleGUIRows

```cpp
GUIRange VisibleGUIRows(std::size_t count, float height, float offset, float viewport) noexcept
```

Constant-time virtualization for rows of equal positive height, including partially visible rows. Invalid or nonfinite inputs give an empty range.
