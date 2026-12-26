# System appearance and notifications

Use [Window](Window.md) on the application thread with at least one live window. Link `Dune::Window` and include `<Dune/Window.hpp>`. All optional modules can stay off. [Service calls](../Reference/Window/Services.md) return `InvalidState` on the wrong thread or without a live window. The last window closes the monitoring session and discards queued replies.

## Follow system appearance

For [GUI themes](GUI.md#themes-and-motion), pass the window to `GUIContext::BeginFrame` on the first frame and forward subsequent application appearance events. The context resolves missing roles and applies application, group and widget overrides. A replay can start from an explicit `SystemAppearance` snapshot.

Read [GetSystemAppearance](../Reference/Window/Services.md#getsystemappearance) once after creating the first window. Each field is optional. For example, an empty `reducedMotion` means the desktop supplied no preference. A contained `false` means animations are allowed. Colors use Core's straight-alpha byte sRGB [Color](../Reference/Core/Color.md#color).

```cpp
#include <Dune/Window.hpp>

int main() {
  dune::Window window{ "Appearance", 600, 400 };
  auto current = dune::GetSystemAppearance();
  if (!current) {
    return 1;
  }
  while (auto event = dune::WaitEvent()) {
    if (event.IsType<dune::EventWindowCloseRequest>() || event.IsType<dune::EventQuit>()) {
      break;
    }
    if (auto *change = event.GetIf<dune::EventAppearanceChanged>()) {
      *current = change->appearance;
      if (change->changed.Contains(dune::AppearanceField::Accent)) {
        window.RequestRedraw();
      }
    }
  }
}
```

The first successful query establishes a baseline. Later queries and [event processing](Window.md#running-the-event-loop) compare samples. Every changed role has its own bit in `changed`, including transitions to or from unavailable. Apply the complete `appearance` snapshot even if `mode` stayed the same. The event has window ID zero. Sampling during the event loop occurs about every 250 ms and can coalesce rapid changes.

| Desktop | Available observations |
| --- | --- |
| macOS | AppKit effective light or dark appearance, system accent, window background, text surface, text, selection, selected text, increased contrast and reduced motion. |
| Windows | App light preference when configured, DWM colorization, classic window and button colors, text and highlighted text colors, high contrast and client animation settings. Classic colors can remain light when the app preference changes. |
| X11 and Wayland | Optional GIO and the Settings portal. Color scheme, accent and contrast depend on the portal. The GNOME interface animation setting supplies reduced motion where exported. Standard window, text and selection roles are unavailable. An unspecified preference stays empty. A missing portal returns `Unsupported`. After a portal restart, query again to reestablish the baseline. |

## Send an export notification

[GetNotificationStatus](../Reference/Window/Services.md#getnotificationstatus) checks availability and authorization without opening a permission prompt. Check the result and `available` first. The desktop can be available while the user has denied access.

* `NotDetermined` requires an explicit request. When `canRequest` is true, call [RequestNotificationPermission](../Reference/Window/Services.md#requestnotificationpermission) in response to a user action. Keep pumping for `EventNotification` with notification ID zero and action `PermissionGranted`, `PermissionDenied` or `PermissionFailed`. A successful request starts this process.
* `Allowed` or `Unknown` permits a submission attempt. Some desktops cannot report permission in advance.
* `Denied` means the user or desktop policy has disabled access. Keep the export result accessible in the application.

```cpp
#include <iostream>
#include <Dune/Window.hpp>

// Call after completing an export on the window thread.
void AnnounceExport() {
  auto result = dune::SendNotification({ "Export complete", "Example.pdf is ready." });
  if (!result) {
    std::cerr << result.error().Message() << '\n';
  } else if (!*result) {
    std::cerr << "Notification permission denied\n";
  } else {
    std::cout << "Accepted notification " << **result << '\n';
  }
}
```

[SendNotification](../Reference/Window/Services.md#sendnotification) takes plain UTF-8 without embedded NUL. The title is 1–256 bytes and the body is at most 4096 bytes. To supply an icon, pass a span of top-down, tightly packed RGBA `Color` pixels and a `Size2u` with each axis in 1–256. The call borrows these values until it returns. Use the defaults to omit the icon. Status, snapshot queries and submission may wait for a desktop service. Keep them out of the drawing loop.

An empty optional reports denied access. An error can indicate an unavailable service (`Unsupported`), a required permission request (`InvalidState`) or service failure (`Platform`). A nonzero ID indicates accepted submission. Focus modes, desktop settings and service behavior control visibility. When `activation` or `dismissal` is supported, match the ID against [EventNotification](../Reference/Window/Services.md#eventnotification) with `Activated` or `Dismissed`. The event's window ID is zero. Keep processing events and allow for callbacks that never arrive.

| Desktop | Submission and interaction |
| --- | --- |
| macOS | Use an application bundle with an identifier for UserNotifications. Unbundled executables report unavailable. An icon becomes a PNG preview attachment. Dune requests alert permission only on explicit request. If another delegate already handles the notification center, Dune leaves it in place and reports interaction callbacks unavailable. Explicit dismissal may produce a callback. |
| Windows | The shell displays a balloon through a temporary notification area icon. The title and body also have limits of 63 and 255 UTF-16 units. Up to 64 pending icons are retained until a click, dismissal, timeout or one minute of inactivity. Explicitly disabled notifications report denied where detectable. There is no permission prompt. |
| X11 and Wayland | Requires optional GIO, a session bus and the freedesktop Notifications service. Activation requires the server's actions capability. Removal and expiration can both report dismissal. The latest 256 submissions can be correlated with native signals. No permission prompt is available. |

## Try the example

Build [Services](../../Examples/Window/Services.cpp) with the core preset.

```sh
cmake --preset core
cmake --build --preset core --target DuneWindowServices
```

Run `Build/Presets/core/Examples/DuneWindowServices` on Linux, adding `.exe` on Windows. On macOS run `Build/Presets/core/Examples/DuneWindowServices.app/Contents/MacOS/DuneWindowServices` from the terminal to see the log.

Change the desktop mode and accent separately. Check the printed palette after each change. Press P to explicitly request permission when needed and N to submit a sample export notification with an icon. The example creates no export file. Try clicking one notification and dismissing another, then compare the reported IDs with the accepted submissions. Press Escape to close.
