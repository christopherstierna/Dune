# Tray · Dune Window

[API index](../README.md) · [Tray guide](../../Modules/Tray.md) · [Window/Tray example](../../../Examples/Window/Tray.cpp)

Link `Dune::Window` and include [`<Dune/Window/Tray.hpp>`](../../../Include/Dune/Window/Tray.hpp). Create and use windows on the main thread. A successful request can be asynchronous. Query capabilities before requesting optional operations. Unsupported operations return `ErrorCode::Unsupported`.

## TrayIcon

```cpp
class TrayIcon
```

Move-only native status item. Create, move and destroy on the window thread. Keep at least one (possibly hidden) window alive and continue pumping events. The last window's destruction removes all icons. An icon never owns a window.

| Member | Contract |
| --- | --- |
| `static std::expected<TrayIcon, Error> Create(const CommandIcon &icon, std::string_view tooltip, const Menu &menu = {})` | Register an icon with the current desktop service. Unsupported without a compatible host. Supply 1–256 pixels per axis in top-down straight RGBA and up to 127 bytes of UTF-8 tooltip without NUL. The icon and menu are copied. Menu leaves must name application commands. Recreate the icon to change its presentation. Activation checks current command state. |
| `~TrayIcon()` | Remove this icon, detach callbacks and discard pending clicks for its ID. |
| `TrayIcon(TrayIcon &&other) noexcept` | Transfer ownership, keeping the same ID. |
| `TrayIcon &operator=(TrayIcon &&other) noexcept` | Remove the previously owned icon and transfer ownership. |
| `TrayIcon(const TrayIcon &) = delete` | Deleted overload. |
| `TrayIcon &operator=(const TrayIcon &) = delete` | Deleted overload. |
| `std::uint64_t Id() const noexcept` | ID carried by EventTrayClick, zero after a move. IDs are never reassigned to another icon. |
