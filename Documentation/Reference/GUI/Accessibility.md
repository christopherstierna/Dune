# Accessibility · Dune GUI

[API index](../README.md) · [GUI guide](../../Modules/GUI.md) · [GUI/Showcase example](../../../Examples/GUI/Showcase.cpp)

Link `Dune::GUI` and include [`<Dune/GUI/Accessibility.hpp>`](../../../Include/Dune/GUI/Accessibility.hpp). Use one context per window. Submit each visible control once per frame on the main thread. Bounds use logical client units. Layout and event replay work without Renderer or a display.

## GUIAccessibility

```cpp
class GUIAccessibility
```

Optional native accessibility bridge. Keep on the main thread and destroy before the owning window. Native callbacks queue actions by stable ID. They never hold a reference to application documents.

| Member | Contract |
| --- | --- |
| `static std::expected<GUIAccessibility, Error> Create(Window &window)` | Attach one bridge to a live window, or report Unsupported if the service is absent. |
| `~GUIAccessibility()` | Release owned resources. |
| `GUIAccessibility(GUIAccessibility &&) noexcept` | Transfer ownership from the source. |
| `GUIAccessibility &operator=(GUIAccessibility &&) noexcept` | Transfer ownership from the source. |
| `GUIAccessibility(const GUIAccessibility &) = delete` | Deleted overload. |
| `GUIAccessibility &operator=(const GUIAccessibility &) = delete` | Deleted overload. |
| `std::expected<void, Error> Publish(const GUIFrame &frame)` | Replace the exposed snapshot after EndFrame. Reject another window's frame. |
| `std::size_t Dispatch(GUIContext &context)` | Forward queued assistive actions before the next BeginFrame. Return the number accepted. |
