#pragma once

#include "Utf8.hpp"

#include <algorithm>
#include <unordered_set>

#include <Dune/Window/Commands.hpp>

namespace dune::detail {
inline bool CommandLabel(std::string_view label) {
  return !label.empty() && label.size() <= 256 && ValidText(label) &&
         std::ranges::none_of(label, [](unsigned char ch) { return ch < 32 || ch == 127; });
}

inline bool ValidCommands(std::span<const Command> commands, bool global) {
  if (commands.size() > 512) {
    return false;
  }
  std::unordered_set<CommandId> ids;
  std::unordered_set<unsigned> checked;
  std::unordered_set<CommandRole> roles;
  for (const auto &command : commands) {
    const auto [width, height] = command.icon.size;
    if (!command.id || !ids.insert(command.id).second || !CommandLabel(command.label) ||
        (command.radioGroup && command.checked && !checked.insert(command.radioGroup).second) ||
        (command.role != CommandRole::Action &&
         (!global || command.role < CommandRole::About || command.role > CommandRole::Quit ||
          !roles.insert(command.role).second)) ||
        width > 64 || height > 64 || (!width != !height) || width * height != command.icon.pixels.size()) {
      return false;
    }
    if (const auto &binding = command.shortcut) {
      auto mods = binding->modifiers;
      mods.Set(Flags{ Modifier::Shift } | Modifier::Control | Modifier::Alt | Modifier::Super |
                   Modifier::CapsLock,
               false);
      if (mods || std::visit([](auto key) { return KeyName(key) == "Unknown"; }, binding->key)) {
        return false;
      }
    }
  }
  return true;
}

inline const Command *Lookup(std::span<const Command> commands, CommandId id) {
  auto found = std::ranges::find(commands, id, &Command::id);
  return found == commands.end() ? nullptr : &*found;
}

// Match ignoring repeat first. A held key must never fall through to a second binding or text.
inline const Command *ResolveShortcut(std::span<const Command> local, std::span<const Command> global,
                                      EventKey key) {
  key.repeated = false;
  for (const auto &command : local) {
    if (command.shortcut && command.shortcut->Matches(key)) {
      return &command;
    }
  }
  for (const auto &command : global) {
    if (command.shortcut && command.shortcut->Matches(key) && !Lookup(local, command.id)) {
      return &command;
    }
  }
  return nullptr;
}

inline bool ValidItems(const Menu &menu, std::span<const Command> local, std::span<const Command> global,
                       unsigned depth, std::size_t &remaining) {
  if (menu.empty() || depth > 8 || menu.size() > remaining) {
    return false;
  }
  remaining -= menu.size();
  for (const auto &item : menu) {
    if (item.command) {
      if (!item.label.empty() || !item.children.empty() ||
          (!Lookup(local, item.command) && !Lookup(global, item.command))) {
        return false;
      }
    } else if (!item.children.empty() || !item.label.empty()) {
      if (!CommandLabel(item.label) || !ValidItems(item.children, local, global, depth + 1, remaining)) {
        return false;
      }
    }
  }
  return true;
}
} // namespace dune::detail
