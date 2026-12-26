# Commands, menus and browser links

[Window guide](Window.md) · [Command API](../Reference/Window/Commands.md) · [Window methods](../Reference/Window/Window.md#window) · [Two documents](../../Examples/Window/Commands.cpp)

Link `Dune::Window` and include `<Dune/Window.hpp>`. All operations run on the window thread while at least one window is alive. Start by giving each action a nonzero 64-bit ID. A label, shortcut or position can change without changing the ID.

## Share one Save action

```cpp
#include <array>
#include <Dune/Window.hpp>

std::expected<void, dune::Error> Configure(dune::Window &owner, bool dirty) {
  using namespace dune;
  const std::array actions{
    Command{ 1, "Save", Shortcut{ Key::S, Modifier::Primary }, dirty },
    Command{ 2, "Edit…", Shortcut{ Key::E, Modifier::Primary } }
  };
  if (auto result = owner.SetCommands(actions); !result) {
    return result;
  }
  if (owner.Capabilities().menuBar) {
    return owner.SetMenuBar({ { 0, "File", { { 1 }, {}, { 2 } } } });
  }
  return {};
}
```

Call `Configure` for each document. Use `SetCommands` again to update Save after an edit or a successful write. Each call replaces the whole list and refreshes the installed bar. Dune copies the data. A moved window retains its actions and pending events. To remove an action, first detach any references with `SetMenuBar({})` or install a new menu.

Route [EventCommand](../Reference/Window/Event.md#eventcommand) by `event.Window()` and `command->id`. A menu choice, a keyboard shortcut and `owner.InvokeCommand(1)` each add one action to the same queue. Dispatch application code when reading the event. In [Commands](../../Examples/Window/Commands.cpp) the Save handler opens a file panel. Cancel keeps the note dirty. Closing either example window ends the demonstration, including any unsaved edits. See [the close decision](Window.md#closing-an-edited-document) for a save prompt.

## Scopes and conflicts

* Register shared actions with `SetApplicationCommands`. Invoking them through a document, [tray menu](Tray.md) or `InvokeApplicationCommand` gives window ID zero. Closing the final window clears application actions.
* The window receiving keyboard input gets first choice. A local ID hides that application ID, including any different shortcut. Among matching [shortcuts](EventLoop.md#bind-an-action), the first in the local list wins, then the first unshadowed application entry. Disabled bindings reserve their combination. A repeated press is consumed without firing unless `allowRepeat` is set.
* A consumed press updates `InputState` and skips ordinary key-down and text delivery. Key releases still update state. Prefer modified shortcuts while editing. Active pre-edit takes priority. Logical keys follow layout changes and physical bindings follow positions.
* Unknown IDs and invalid models return `InvalidArgument`. Direct activation of a disabled command returns `InvalidState`. Changes never rewrite already queued events. Destroying a document discards its pending local actions.

## Bars and context menus

[Dune-drawn menus](GUI.md#popups-and-menus) accept a span of `Command` values and return the selected ID. For a registered command, invoke it once with `window.InvokeCommand(*selection)` and handle the queued event. Avoid handling the same ID in both paths. Native menus remain available with GUI disabled.

Use up to 512 commands per scope. Labels are nonempty UTF-8 of at most 256 bytes without ASCII control characters. The application sets enabled, checked and radio states. Only one action per nonzero radio group can be checked in a scope. Supply a tightly packed, top-down straight RGBA icon up to 64 × 64 pixels, or omit it.

Use `{ id }` for a leaf, `{}` for a separator and `{ 0, "Title", children }` for a submenu. A tree can have 512 items including separators and eight levels. A bar contains top-level submenus. A popup accepts leaves at the root. Check `menuBar` and `contextMenu` independently. Unsupported desktops keep the registered keyboard actions.

```cpp
#include <Dune/Window.hpp>

std::expected<void, dune::Error> Popup(dune::Window &owner, const dune::EventMouseButton &press) {
  if (!press.pressed && press.button == dune::MouseButton::Right && owner.Capabilities().contextMenu) {
    return owner.ShowContextMenu({ { 1 }, { 2 } }, press.position);
  }
  return {};
}
```

Use a point inside the client area in logical units. Open on button release so a native pointer grab can finish first. The desktop positions the popup and tracks input. Rendering may pause. Leave the owner alive until the call returns. Escape and outside dismissal queue no selection. Handle the chosen command in the normal event loop.

Application actions can use the unique roles `About`, `Settings` and `Quit`. Put their IDs in a menu. AppKit moves these entries to its application submenu and follows the key document. A Quit action queues [EventQuit](../Reference/Window/Event.md#eventquit) once. The application decides when to exit. See [native support](../Backends/Window.md#desktop-integration).

## Open documentation

Call [OpenInBrowser](../Reference/Window/Commands.md#openinbrowser) from a Help command. Pass an absolute ASCII HTTP or HTTPS URL up to 8192 bytes. Use a DNS name, IPv4 address or bracketed IPv6 address and an optional port from 1 to 65535. Percent-encode spaces and non-ASCII bytes. Credentials, malformed escapes, embedded NUL, other schemes and relative paths are rejected.

The request goes directly to the desktop with its query and fragment intact. Success means acceptance. The browser handles navigation and any page errors. Expect `Unsupported` without a handler or service and `Platform` if dispatch fails. The [example](../../Examples/Window/Commands.cpp) opens the CMake manual on Help or F1.
