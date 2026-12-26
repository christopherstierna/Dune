#pragma once

#include <expected>
#include <optional>
#include <span>
#include <string_view>

#include <Dune/Core/Color.hpp>
#include <Dune/Core/Error.hpp>
#include <Dune/Window/Event.hpp>

namespace dune {
/// @addtogroup Window
/// @{

/// Standard application menu positions on macOS. Quit always queues EventQuit.
enum class CommandRole { Action, About, Settings, Quit };

/// Optional owned, top-down straight RGBA menu image. Supply 1–64 pixels per axis or leave both fields empty.
/// TrayIcon accepts 1–256.
struct CommandIcon {
  Size2u size{};               ///< Width and height in pixels.
  std::vector<Color> pixels{}; ///< Exactly width times height entries.
};

/// One action in a window or application command list. Replace the list to change state.
struct Command {
  CommandId id{};                     ///< Nonzero, unique in this scope.
  std::string label;                  ///< Single line UTF-8, 1–256 bytes without tabs or NUL.
  std::optional<Shortcut> shortcut{}; ///< First matching binding wins, window before application.
  bool enabled = true;                ///< Disabled actions cannot enqueue a command.
  bool checked{};                     ///< Application-owned check state.
  unsigned radioGroup{}; ///< Nonzero marks a radio choice. At most one checked per group in the list.
  CommandRole role{};    ///< Special roles require application scope and are unique.
  CommandIcon icon{};    ///< Optional menu artwork.
};

/// A command reference {id}, a separator {} or a submenu {0, label, children}.
/// Submenu labels have the same limits as Command::label.
struct MenuItem {
  CommandId command{};              ///< Nonzero only for a leaf.
  std::string label{};              ///< Submenu title, otherwise empty.
  std::vector<MenuItem> children{}; ///< Nonempty only for a submenu.
};

/// Up to 512 items including separators, up to eight levels deep.
using Menu = std::vector<MenuItem>;

/// Replace up to 512 application actions on the window thread with a live window.
/// Installed bars must still resolve. Last window destruction clears the list.
[[nodiscard]] DUNE_WINDOW_API std::expected<void, Error>
SetApplicationCommands(std::span<const Command> commands);
/// Queue an enabled application action on the window thread. Unknown IDs return
/// InvalidArgument, disabled commands and calls without a live window return InvalidState.
[[nodiscard]] DUNE_WINDOW_API std::expected<void, Error> InvokeApplicationCommand(CommandId id);

/// Ask the default browser to open an absolute ASCII HTTP(S) URL (up to 8192 bytes).
/// Use DNS names, IPv4 or bracketed IPv6, no credentials. Percent-encode non-ASCII bytes.
/// Call on the window thread with a live window. Success reports desktop acceptance only.
[[nodiscard]] DUNE_WINDOW_API std::expected<void, Error> OpenInBrowser(std::string_view url);
/// @}
} // namespace dune
