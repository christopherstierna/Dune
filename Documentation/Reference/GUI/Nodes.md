# Nodes · Dune GUI

[API index](../README.md) · [GUI guide](../../Modules/GUI.md) · [GUI/Showcase example](../../../Examples/GUI/Showcase.cpp)

Link `Dune::GUI` and include [`<Dune/GUI/Nodes.hpp>`](../../../Include/Dune/GUI/Nodes.hpp). Use one context per window. Submit each visible control once per frame on the main thread. Bounds use logical client units. Layout and event replay work without Renderer or a display.

## GUIPin

```cpp
struct GUIPin
```

Pins have globally unique IDs. Only equal nonzero type keys can be connected.

| Member | Contract |
| --- | --- |
| `GUIId id{}, type{}` | Application pin and data type. |
| `std::string_view label` | Borrowed pin name. |

## GUINode

```cpp
struct GUINode
```

Application-owned node. Height follows its rows of pins.

| Member | Contract |
| --- | --- |
| `GUIId id{}` | Unique node key. |
| `std::string_view title` | Borrowed header. |
| `Point2f position{}` | Top left in graph space. |
| `float width = 168` | Graph units, at least 64. |
| `std::span<const GUIPin> inputs{}, outputs{}` | Left and right pins. |
| `Rectf Bounds() const noexcept` | Node body in graph units, including its header and pin rows. |

## GUILink

```cpp
struct GUILink
```

A directed edge proposed or supplied by the application.

| Member | Contract |
| --- | --- |
| `GUIId output{}, input{}` | Output and input pin IDs. |
| `bool operator==(const GUILink &) const = default` | Compare all fields for equality. |

## GUIViewport

```cpp
struct GUIViewport
```

View state owned by the application. Pan is measured in logical client units.

| Member | Contract |
| --- | --- |
| `Vector2f pan{}` | Offset of graph origin from canvas origin. |
| `float zoom = 1` | Logical units per graph unit in [0.25, 4]. |
| `Point2f ToClient(Rectf canvas, Point2f point) const noexcept` | Map graph coordinates to client space. |
| `Point2f ToGraph(Rectf canvas, Point2f point) const noexcept` | Map client coordinates back to graph space. |

## GUINodeMove

```cpp
struct GUINodeMove
```

A proposed replacement position. The application decides whether to apply it.

| Member | Contract |
| --- | --- |
| `GUIId id{}` | Node key. |
| `Point2f position{}` | New graph coordinates. |

## GUIGraphEdit

See the [node canvas](../../Modules/GUI.md#node-editor) and [application model](../../../Examples/GUI/Showcase/Graph.hpp).

```cpp
struct GUIGraphEdit
```

Graph changes are proposals only. Selection is a complete replacement when engaged.

| Member | Contract |
| --- | --- |
| `std::optional<std::vector<GUIId>> selection{}` | Selected node IDs. |
| `std::vector<GUINodeMove> moves{}` | One position per moved node. Key repeats accumulate. |
| `std::optional<GUILink> connect{}, disconnect{}` | Compatible proposed connection or removed link. |
| `std::vector<GUIId> remove{}` | Nodes proposed for deletion. |
| `bool rejected{}` | Incompatible or duplicate connection released. |

## GUIPinPosition

```cpp
Point2f GUIPinPosition(const GUINode &node, bool output, std::size_t index)
```

Positions used by the canvas for hit testing, link endpoints and drawing. Invalid pin indices or node dimensions throw std::invalid_argument.
