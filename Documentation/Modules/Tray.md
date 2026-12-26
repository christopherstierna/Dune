# System tray and menu bar icons

[Window guide](Window.md) · [Tray API](../Reference/Window/Tray.md) · [Tray example](../../Examples/Window/Tray.cpp)

Use a [`TrayIcon`](../../Include/Dune/Window/Tray.hpp) to restore a hidden document or offer quick actions. Link `Dune::Window` and include `<Dune/Window.hpp>`. All operations run on the window thread.

## Keep a window alive

Run the example with optional modules off.

```sh
cmake --preset core
cmake --build --preset core --target DuneWindowTray
Build/Presets/core/Examples/DuneWindowTray
```

On Windows use `Build\Presets\core\Examples\DuneWindowTray.exe`. Press H to hide the window. Click the icon to restore it or use its context menu to choose **Restore window**. Hide it again and choose **Quit**. Check that the icon disappears. If the desktop has no compatible tray, the example reports the error before it can hide the window.

Wayland lacks visibility control. There the example leaves the window visible and requests focus when the icon or **Focus window** action is chosen. The compositor can reject this request.

Create at least one window first. Call `SetApplicationCommands` to register the actions and refer to them by ID in the menu. For an icon with no menu, omit the third argument.

```cpp
#include <array>
#include <Dune/Window.hpp>

std::expected<dune::TrayIcon, dune::Error> RegisterTray() {
  const std::array commands{
    dune::Command{ 1, "Restore window" },
    dune::Command{ .id = 2, .label = "Quit", .role = dune::CommandRole::Quit }
  };
  if (auto result = dune::SetApplicationCommands(commands); !result) {
    return std::unexpected(result.error());
  }
  dune::CommandIcon image{ { 16, 16 }, std::vector<dune::Color>(256, dune::Color::Blue) };
  return dune::TrayIcon::Create(image, "Documents", { { 1 }, {}, { 2 } });
}
```

Keep the successful result alive. `TrayIcon::Create` copies the tooltip, pixels and menu. Supply up to 127 bytes of UTF-8 without NUL and a top-down array of straight RGBA colors, 1–256 pixels per axis. The menu can use submenus and separators. Recreate the icon to refresh its presentation after replacing command labels, checks or enabled states. Activation still checks the current application command list.

Keep calling [`WaitEvent` or `PollEvent`](Window.md#running-the-event-loop) after `window.SetVisible(false)`. A tray icon does not extend the event loop. Closing the final window removes every icon, even if a `TrayIcon` object survives.

## Handle clicks and commands

| Application event | Handler |
| --- | --- |
| `EventTrayClick` | Compare `id` with `tray->Id()`. For `MouseButton::Left`, call `window.SetVisible(true)` and optionally request focus. Check both results. |
| `EventCommand` | Route by application command ID. The example uses ID 1 to restore the window. |
| `EventQuit` | Leave the event loop when ready. The Quit role generates this event directly. |

These events carry window ID zero. A context click can precede a menu command. Perform the chosen action only on the command. Moving an icon preserves its ID. Destruction detaches callbacks and discards queued clicks for that ID. A command already selected remains an application event.

## Desktop support

| Desktop | Integration and limits |
| --- | --- |
| macOS | AppKit status item. Left click sends a click event. Right click opens an optional native menu. |
| Windows | Shell notification area. A private window handles mouse and keyboard activation and re-registers after a taskbar restart. Icons may appear in the overflow area. |
| X11 and Wayland | Optional GIO, a session bus and a registered KDE StatusNotifier host. The host chooses how to show the icon and which activations to forward. Menus require a host supporting DBusMenu. The exported snapshot includes labels, enabled state, checks and radio groups. It omits per-command images and accelerator labels. Recreate after a watcher restart. |

`ErrorCode::Unsupported` indicates an unavailable service. A successful registration cannot guarantee visibility or continued availability. Provide another path to restore hidden windows when possible. A compositor may deny focus.

See [argument tests](../../Tests/Tray.cpp), [live lifecycle checks](../../Tests/TrayLive.cpp) and [DBusMenu tests](../../Tests/TrayProtocol.cpp).
