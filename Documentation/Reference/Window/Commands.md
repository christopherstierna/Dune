# Commands · Dune Window

[API index](../README.md) · [Commands guide](../../Modules/Commands.md) · [Window/Commands example](../../../Examples/Window/Commands.cpp)

Link `Dune::Window` and include [`<Dune/Window/Commands.hpp>`](../../../Include/Dune/Window/Commands.hpp). Create and use windows on the main thread. A successful request can be asynchronous. Query capabilities before requesting optional operations. Unsupported operations return `ErrorCode::Unsupported`.

## CommandRole

```cpp
enum class CommandRole
```

Standard application menu positions on macOS. Quit always queues EventQuit.

`Action` · `About` · `Settings` · `Quit`

## CommandIcon

```cpp
struct CommandIcon
```

Optional owned, top-down straight RGBA menu image. Supply 1–64 pixels per axis or leave both fields empty. TrayIcon accepts 1–256.

| Member | Contract |
| --- | --- |
| `Size2u size{}` | Width and height in pixels. |
| `std::vector<Color> pixels{}` | Exactly width times height entries. |

## Command

```cpp
struct Command
```

One action in a window or application command list. Replace the list to change state.

| Member | Contract |
| --- | --- |
| `CommandId id{}` | Nonzero, unique in this scope. |
| `std::string label` | Single line UTF-8, 1–256 bytes without tabs or NUL. |
| `std::optional<Shortcut> shortcut{}` | First matching binding wins, window before application. |
| `bool enabled = true` | Disabled actions cannot enqueue a command. |
| `bool checked{}` | Application-owned check state. |
| `unsigned radioGroup{}` | Nonzero marks a radio choice. At most one checked per group in the list. |
| `CommandRole role{}` | Special roles require application scope and are unique. |
| `CommandIcon icon{}` | Optional menu artwork. |

## MenuItem

```cpp
struct MenuItem
```

A command reference {id}, a separator {} or a submenu {0, label, children}. Submenu labels have the same limits as Command::label.

| Member | Contract |
| --- | --- |
| `CommandId command{}` | Nonzero only for a leaf. |
| `std::string label{}` | Submenu title, otherwise empty. |
| `std::vector<MenuItem> children{}` | Nonempty only for a submenu. |

## Menu

```cpp
using Menu = std::vector<MenuItem>
```

Up to 512 items including separators, up to eight levels deep.

## SetApplicationCommands

```cpp
std::expected<void, Error> SetApplicationCommands(std::span<const Command> commands)
```

Replace up to 512 application actions on the window thread with a live window. Installed bars must still resolve. Last window destruction clears the list.

## InvokeApplicationCommand

```cpp
std::expected<void, Error> InvokeApplicationCommand(CommandId id)
```

Queue an enabled application action on the window thread. Unknown IDs return InvalidArgument, disabled commands and calls without a live window return InvalidState.

## OpenInBrowser

```cpp
std::expected<void, Error> OpenInBrowser(std::string_view url)
```

Ask the default browser to open an absolute ASCII HTTP(S) URL (up to 8192 bytes). Use DNS names, IPv4 or bracketed IPv6, no credentials. Percent-encode non-ASCII bytes. Call on the window thread with a live window. Success reports desktop acceptance only.
