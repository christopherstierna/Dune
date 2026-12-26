#include "Commands.hpp"

#include "CommandModel.hpp"

namespace dune {
namespace {
// Main-thread state exists only while windows are alive. Bar owners are stable across Window moves.
std::vector<Command> application;
std::vector<detail::WindowPeer *> bars;

auto Invalid() {
  return std::unexpected(
      Error{ ErrorCode::InvalidArgument, "Invalid command, menu or unresolved command ID" });
}
auto Unavailable() {
  return std::unexpected(
      Error{ ErrorCode::InvalidState, "Commands require a live owner on the window thread" });
}

detail::Status Replace(detail::WindowPeer *owner, std::span<const Command> commands) {
  if (!detail::ValidCommands(commands, !owner)) {
    return Invalid();
  }
  auto &current = owner ? owner->commands : application;
  std::vector<Command> previous(commands.begin(), commands.end());
  current.swap(previous);
#ifdef DUNE_WINDOW_MENUS
  for (auto *peer : bars) {
    if ((!owner || peer == owner) && !detail::ValidateMenu(peer->menuBar, peer)) {
      current.swap(previous);
      return Invalid();
    }
  }
  for (auto *peer : bars) {
    if (!owner || peer == owner) {
      if (auto result = detail::InstallBar(*peer, peer->menuBar); !result) {
        current.swap(previous);
        for (auto *installed : bars) {
          if (installed == peer) {
            break;
          }
          if (!owner) {
            (void)detail::InstallBar(*installed, installed->menuBar);
          }
        }
        return result;
      }
    }
  }
#endif
  return {};
}
} // namespace

namespace detail {
void ReleaseCommands() {
  application.clear();
}

void DetachMenus(WindowPeer &owner) {
#ifdef DUNE_WINDOW_MENUS
  DestroyMenus(owner);
  std::erase(bars, &owner);
#else
  (void)owner;
#endif
}

Status ValidateMenu(const Menu &menu, const WindowPeer *owner) {
  if (menu.empty()) {
    return {};
  }
  std::size_t remaining = 512;
  const auto local = owner ? std::span<const Command>(owner->commands) : std::span<const Command>{};
  if (!ValidItems(menu, local, application, 1, remaining)) {
    return Invalid();
  }
  return {};
}

const Command *FindCommand(CommandId id, const WindowPeer *owner) {
  if (owner) {
    if (const auto *command = Lookup(owner->commands, id)) {
      return command;
    }
  }
  return Lookup(application, id);
}

Status InvokeCommand(WindowPeer *owner, CommandId id) {
  const auto *local = owner ? Lookup(owner->commands, id) : nullptr;
  const auto *command = local ? local : Lookup(application, id);
  if (!command) {
    return Invalid();
  }
  if (!command->enabled) {
    return std::unexpected(Error{ ErrorCode::InvalidState, "Command is disabled" });
  }
  if (command->role == CommandRole::Quit) {
    EmitGlobal(EventQuit{});
  } else if (local) {
    owner->Emit(EventCommand{ id });
  } else {
    EmitGlobal(EventCommand{ id });
  }
  return {};
}

bool DispatchShortcut(WindowPeer &owner, EventKey key, TranslateShortcut translate, void *native) {
  if (owner.preediting || !key.pressed) {
    return false;
  }
  const auto *command = ResolveShortcut(owner.commands, application, key);
  if (!command) {
    return false;
  }
  owner.input.Apply(Event{ owner.id, key });
  if (command->enabled && (!key.repeated || command->shortcut->allowRepeat)) {
    const auto id = command->id;
    if (!translate || !translate(owner, id, native)) {
      (void)InvokeCommand(&owner, id);
    }
  }
  return true;
}
} // namespace detail

detail::Status SetApplicationCommands(std::span<const Command> commands) {
  if (!detail::IsWindowThread()) {
    return Unavailable();
  }
  return Replace(nullptr, commands);
}

detail::Status InvokeApplicationCommand(CommandId id) {
  if (!detail::IsWindowThread()) {
    return Unavailable();
  }
  return detail::InvokeCommand(nullptr, id);
}

detail::Status Window::SetCommands(std::span<const Command> commands) {
  if (!detail::IsWindowThread() || !peer) {
    return Unavailable();
  }
  return Replace(peer.get(), commands);
}

detail::Status Window::InvokeCommand(CommandId command) {
  if (!detail::IsWindowThread() || !peer) {
    return Unavailable();
  }
  return detail::InvokeCommand(peer.get(), command);
}

detail::Status Window::SetMenuBar(const Menu &menu) {
  if (!detail::IsWindowThread() || !peer) {
    return Unavailable();
  }
  if (!menu.empty() &&
      (!detail::ValidateMenu(menu, peer.get()) ||
       std::ranges::any_of(menu, [](const MenuItem &item) { return item.children.empty(); }))) {
    return Invalid();
  }
#ifdef DUNE_WINDOW_MENUS
  Menu copy = menu;
  if (!menu.empty() && peer->menuBar.empty()) {
    bars.reserve(bars.size() + 1);
  }
  if (auto result = detail::InstallBar(*peer, copy); !result) {
    return result;
  }
  if (menu.empty()) {
    std::erase(bars, peer.get());
  } else if (peer->menuBar.empty()) {
    bars.push_back(peer.get());
  }
  peer->menuBar.swap(copy);
  return {};
#else
  return detail::Unsupported("Native menu bar");
#endif
}

detail::Status Window::ShowContextMenu(const Menu &menu, Point2f position) {
  if (!detail::IsWindowThread() || !peer) {
    return Unavailable();
  }
  const auto size = Size();
  if (menu.empty() || !(position.x >= 0 && position.y >= 0 && position.x < size.x && position.y < size.y) ||
      !detail::ValidateMenu(menu, peer.get())) {
    return Invalid();
  }
#ifdef DUNE_WINDOW_MENUS
  return detail::PopupMenu(peer.get(), menu, nullptr, position);
#elif defined(DUNE_WINDOW_GTK_X11)
  return detail::GtkPopup(*peer, menu, position);
#else
  return detail::Unsupported("Native context menu");
#endif
}
} // namespace dune
