#pragma once

#include <gio/gio.h>

#include <Dune/Window/Commands.hpp>

namespace dune::detail {
// Export a bounded, immutable DBusMenu snapshot. Wire indices are local positions,
// independent of the application's 64-bit IDs. Activation rechecks the command list.
class StatusMenu {
public:
  using Resolve = const Command *(*)(CommandId);
  using Activate = void (*)(CommandId);

  StatusMenu(const Menu &menu, Resolve resolve) {
    Append(0, menu, resolve);
  }

  // GDBus verifies the tuple signature. A null result means invalid arguments.
  GVariant *Call(std::string_view method, GVariant *arguments, Activate activate) const {
    if (method == "GetGroupProperties" || method == "EventGroup" || method == "AboutToShowGroup") {
      g_autoptr(GVariant) entries = g_variant_get_child_value(arguments, 0);
      const auto count = g_variant_n_children(entries);
      if (count > 513) {
        return nullptr;
      }
      GVariantBuilder result;
      const bool query = method == "GetGroupProperties";
      g_variant_builder_init(&result, G_VARIANT_TYPE(query ? "a(ia{sv})" : "ai"));
      if (query && !count) {
        for (int index = 0; Valid(index); ++index) {
          g_variant_builder_add(&result, "(i@a{sv})", index, Properties(index));
        }
      }
      for (gsize i = 0; i < count; ++i) {
        int index{};
        const char *action{};
        if (method == "EventGroup") {
          g_variant_get_child(entries, i, "(i&svu)", &index, &action, nullptr, nullptr);
        } else {
          g_variant_get_child(entries, i, "i", &index);
        }
        if (Valid(index)) {
          if (query) {
            g_variant_builder_add(&result, "(i@a{sv})", index, Properties(index));
          } else if (action) {
            Select(index, action, activate);
          }
        } else if (!query) {
          g_variant_builder_add(&result, "i", index);
        }
      }
      if (method == "AboutToShowGroup") {
        return g_variant_new("(@aiai)", g_variant_new_array(G_VARIANT_TYPE_INT32, nullptr, 0), &result);
      }
      return query ? g_variant_new("(a(ia{sv}))", &result) : g_variant_new("(ai)", &result);
    }

    int index{};
    g_variant_get_child(arguments, 0, "i", &index);
    if (!Valid(index)) {
      return nullptr;
    }
    if (method == "GetLayout") {
      int depth{};
      g_variant_get_child(arguments, 1, "i", &depth);
      return g_variant_new("(u@(ia{sv}av))", 1u, Layout(index, depth));
    }
    if (method == "AboutToShow") {
      return g_variant_new("(b)", FALSE);
    }
    const char *name{};
    g_variant_get_child(arguments, 1, "&s", &name);
    if (method == "GetProperty") {
      g_autoptr(GVariant) fields = g_variant_ref_sink(Properties(index));
      g_autoptr(GVariant) value = g_variant_lookup_value(fields, name, nullptr);
      return value ? g_variant_new("(v)", value) : nullptr;
    }
    Select(index, name, activate);
    return g_variant_new("()");
  }

private:
  struct MenuNode {
    CommandId command{};
    std::string label;
    std::vector<int> children;
    bool enabled = true;
    bool radio{};
    bool checked{};
  };

  std::vector<MenuNode> nodes{ 1 };
  void Append(int parent, const Menu &menu, Resolve resolve) {
    for (const auto &item : menu) {
      const auto index = static_cast<int>(nodes.size());
      nodes[parent].children.push_back(index);
      auto &node = nodes.emplace_back();
      auto label = std::string_view(item.label);
      if (const auto *command = resolve(item.command)) {
        node.command = item.command;
        node.enabled = command->enabled;
        node.checked = command->checked;
        node.radio = command->radioGroup != 0;
        label = command->label;
      }
      for (char ch : label) {
        if (ch == '_') {
          node.label += '_'; // DBusMenu reserves a single underscore for mnemonics.
        }
        node.label += ch;
      }
      Append(index, item.children, resolve);
    }
  }

  GVariant *Properties(int index) const {
    const auto &node = nodes[index];
    GVariantBuilder fields;
    g_variant_builder_init(&fields, G_VARIANT_TYPE_VARDICT);
    if (!node.children.empty()) {
      g_variant_builder_add(&fields, "{sv}", "children-display", g_variant_new_string("submenu"));
    }
    if (index && !node.command && node.children.empty()) {
      g_variant_builder_add(&fields, "{sv}", "type", g_variant_new_string("separator"));
    } else {
      g_variant_builder_add(&fields, "{sv}", "label", g_variant_new_string(node.label.c_str()));
      g_variant_builder_add(&fields, "{sv}", "enabled", g_variant_new_boolean(node.enabled));
      if (node.radio || node.checked) {
        g_variant_builder_add(&fields, "{sv}", "toggle-type",
                              g_variant_new_string(node.radio ? "radio" : "checkmark"));
        g_variant_builder_add(&fields, "{sv}", "toggle-state", g_variant_new_int32(node.checked ? 1 : 0));
      }
    }
    return g_variant_builder_end(&fields);
  }

  GVariant *Layout(int index, int depth) const {
    GVariantBuilder children;
    g_variant_builder_init(&children, G_VARIANT_TYPE("av"));
    if (depth) {
      for (int child : nodes[index].children) {
        g_variant_builder_add(&children, "v", Layout(child, depth > 0 ? depth - 1 : -1));
      }
    }
    return g_variant_new("(i@a{sv}av)", index, Properties(index), &children);
  }

  bool Valid(int index) const {
    return index >= 0 && static_cast<std::size_t>(index) < nodes.size();
  }

  void Select(int index, std::string_view action, Activate activate) const {
    if (activate && action == "clicked" && nodes[index].command && nodes[index].enabled) {
      activate(nodes[index].command);
    }
  }
};
} // namespace dune::detail
