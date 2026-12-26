#pragma once

#include "Accessibility.hpp"

#include <algorithm>
#include <cmath>
#include <gio/gio.h>
#include <unordered_map>

#include <Dune/Core/Version.hpp>

namespace dune::detail::at_spi {
inline constexpr auto Base = "/org/a11y/atspi/accessible";
inline constexpr auto Root = "/org/a11y/atspi/accessible/root";
inline constexpr auto Null = "/org/a11y/atspi/null";
inline constexpr auto Registry = "org.a11y.atspi.Registry";
inline constexpr auto Socket = "org.a11y.atspi.Socket";
inline constexpr auto Accessible = "org.a11y.atspi.Accessible";
inline constexpr auto Application = "org.a11y.atspi.Application";
inline constexpr auto Component = "org.a11y.atspi.Component";
inline constexpr auto Action = "org.a11y.atspi.Action";

// AT-SPI is a separate accessibility bus, independent of X11, Wayland and any widget toolkit.
inline constexpr auto Protocol = R"xml(<node>
  <interface name="org.a11y.atspi.Accessible">
    <property name="Name" type="s" access="read"/>
    <property name="Description" type="s" access="read"/>
    <property name="AccessibleId" type="s" access="read"/>
    <property name="Locale" type="s" access="read"/>
    <property name="Parent" type="(so)" access="read"/>
    <property name="ChildCount" type="i" access="read"/>
    <method name="GetChildren"><arg type="a(so)" direction="out"/></method>
    <method name="GetChildAtIndex"><arg type="i"/><arg type="(so)" direction="out"/></method>
    <method name="GetIndexInParent"><arg type="i" direction="out"/></method>
    <method name="GetRole"><arg type="u" direction="out"/></method>
    <method name="GetRoleName"><arg type="s" direction="out"/></method>
    <method name="GetLocalizedRoleName"><arg type="s" direction="out"/></method>
    <method name="GetState"><arg type="au" direction="out"/></method>
    <method name="GetInterfaces"><arg type="as" direction="out"/></method>
    <method name="GetRelationSet"><arg type="a(ua(so))" direction="out"/></method>
    <method name="GetAttributes"><arg type="a{ss}" direction="out"/></method>
    <method name="GetApplication"><arg type="(so)" direction="out"/></method>
  </interface>
  <interface name="org.a11y.atspi.Application">
    <property name="ToolkitName" type="s" access="read"/>
    <property name="Version" type="s" access="read"/>
    <property name="ToolkitVersion" type="s" access="read"/>
    <property name="AtspiVersion" type="s" access="read"/>
    <property name="Id" type="i" access="readwrite"/>
    <method name="GetLocale"><arg type="u"/><arg type="s" direction="out"/></method>
    <method name="GetApplicationBusAddress"><arg type="s" direction="out"/></method>
  </interface>
  <interface name="org.a11y.atspi.Component">
    <method name="GetExtents"><arg type="u"/><arg type="(iiii)" direction="out"/></method>
    <method name="GetPosition"><arg type="u"/><arg type="i" direction="out"/><arg type="i" direction="out"/></method>
    <method name="GetSize"><arg type="i" direction="out"/><arg type="i" direction="out"/></method>
    <method name="GrabFocus"><arg type="b" direction="out"/></method>
    <method name="Contains"><arg type="i"/><arg type="i"/><arg type="u"/><arg type="b" direction="out"/></method>
    <method name="GetLayer"><arg type="u" direction="out"/></method>
    <method name="GetAlpha"><arg type="d" direction="out"/></method>
  </interface>
  <interface name="org.a11y.atspi.Action">
    <property name="NActions" type="i" access="read"/>
    <method name="GetName"><arg type="i"/><arg type="s" direction="out"/></method>
    <method name="GetDescription"><arg type="i"/><arg type="s" direction="out"/></method>
    <method name="GetLocalizedName"><arg type="i"/><arg type="s" direction="out"/></method>
    <method name="GetKeyBinding"><arg type="i"/><arg type="s" direction="out"/></method>
    <method name="GetActions"><arg type="a(sss)" direction="out"/></method>
    <method name="DoAction"><arg type="i"/><arg type="b" direction="out"/></method>
  </interface>
</node>)xml";

// Numeric roles and state bit positions are part of the AT-SPI wire protocol.
struct Role {
  guint32 number;
  const char *name;
};
inline constexpr Role RoleFor(GUIRole role) {
  switch (role) {
  case GUIRole::Label:
    return { 29, "label" };
  case GUIRole::Button:
  case GUIRole::Node:
  case GUIRole::Pin:
    return { 43, "push button" };
  case GUIRole::Image:
    return { 27, "image" };
  case GUIRole::Checkbox:
  case GUIRole::Switch:
    return { 7, "check box" };
  case GUIRole::Radio:
    return { 44, "radio button" };
  case GUIRole::Progress:
    return { 42, "progress bar" };
  case GUIRole::SpinButton:
    return { 52, "spin button" };
  case GUIRole::Slider:
    return { 51, "slider" };
  case GUIRole::Password:
    return { 40, "password text" };
  case GUIRole::Search:
  case GUIRole::TextField:
    return { 79, "entry" };
  case GUIRole::Scroll:
    return { 49, "scroll pane" };
  case GUIRole::Separator:
    return { 50, "separator" };
  case GUIRole::Splitter:
    return { 53, "split pane" };
  case GUIRole::Combo:
    return { 11, "combo box" };
  case GUIRole::Dialog:
    return { 16, "dialog" };
  case GUIRole::Tab:
    return { 37, "page tab" };
  case GUIRole::List:
    return { 31, "list" };
  case GUIRole::TreeItem:
    return { 91, "tree item" };
  case GUIRole::ListItem:
    return { 32, "list item" };
  case GUIRole::Table:
    return { 55, "table" };
  case GUIRole::Column:
    return { 57, "table column header" };
  case GUIRole::MenuBar:
    return { 34, "menu bar" };
  case GUIRole::MenuItem:
    return { 35, "menu item" };
  case GUIRole::ToolBar:
    return { 63, "tool bar" };
  case GUIRole::Canvas:
    return { 6, "canvas" };
  default:
    return { 39, "panel" };
  }
}
struct Operation {
  GUIAction action;
  const char *name;
};
inline constexpr Operation Operations[] = { { GUIAction::Activate, "click" },
                                            { GUIAction::Increment, "increment" },
                                            { GUIAction::Decrement, "decrement" },
                                            { GUIAction::Dismiss, "dismiss" },
                                            { GUIAction::Focus, "focus" } };

struct LinuxBridge final : GUIBridge {
  GMainContext *context = g_main_context_new();
  GDBusNodeInfo *info = g_dbus_node_info_new_for_xml(Protocol, nullptr);
  GDBusConnection *bus{};
  guint registration{};
  std::weak_ptr<GUIActions> actions;
  std::string name, parentName, parentPath = Null;
  gint appId{};
  std::vector<GUIElement> items;
  std::vector<std::string> paths;
  std::unordered_map<std::string, std::size_t> indices;
  GUIId focus{};
  LinuxBridge() = default;
  LinuxBridge(const LinuxBridge &) = delete;
  LinuxBridge &operator=(const LinuxBridge &) = delete;
  ~LinuxBridge() override {
    if (bus) {
      if (registration) {
        g_dbus_connection_unregister_subtree(bus, registration);
      }
      g_dbus_connection_close(bus, nullptr, nullptr, nullptr);
      g_object_unref(bus);
    }
    if (info) {
      g_dbus_node_info_unref(info);
    }
    g_main_context_unref(context);
  }
  void Pump() override {
    for (unsigned i = 0; i < 64 && g_main_context_iteration(context, FALSE); ++i) {
    }
  }
  std::expected<void, Error> Publish(const GUIFrame &frame) override {
    if (g_dbus_connection_is_closed(bus)) {
      return std::unexpected(Error{ ErrorCode::Platform, "AT-SPI bus disconnected" });
    }
    items.assign(frame.elements.begin(), frame.elements.end());
    indices.clear();
    paths.clear();
    for (std::size_t i = 0; i < items.size(); ++i) {
      auto &item = items[i];
      auto path = std::string(Base) + (item.id ? "/i" + std::to_string(item.id) : "/d" + std::to_string(i));
      indices.emplace(path, i);
      paths.push_back(path);
      if (item.focused && item.id != focus) {
        g_dbus_connection_emit_signal(
            bus, nullptr, path.c_str(), "org.a11y.atspi.Event.Object", "StateChanged",
            g_variant_new("(siiva{sv})", "focused", 1, 0, g_variant_new_int32(0), nullptr), nullptr);
      }
    }
    focus = frame.focus;
    Pump();
    return {};
  }
  const GUIElement *Find(const char *path) const {
    auto found = indices.find(path);
    return found == indices.end() ? nullptr : &items[found->second];
  }
  static GVariant *Property(GDBusConnection *, const gchar *, const gchar *path, const gchar *,
                            const gchar *property, GError **, gpointer data) {
    const auto &self = *static_cast<LinuxBridge *>(data);
    auto e = self.Find(path);
    std::string_view key = property;
    if (key == "Parent") {
      return e ? g_variant_new("(so)", self.name.c_str(), Root)
               : g_variant_new("(so)", self.parentName.c_str(), self.parentPath.c_str());
    }
    if (key == "ChildCount") {
      return g_variant_new_int32(e ? 0 : static_cast<gint>(self.items.size()));
    }
    if (key == "Name") {
      return g_variant_new_string(e ? e->name.c_str() : "Dune");
    }
    if (key == "AccessibleId") {
      return g_variant_new_string(path);
    }
    if (key == "Description") {
      return g_variant_new_string(e ? e->value.c_str() : "");
    }
    if (key == "NActions") {
      gint count = 0;
      for (auto op : Operations) {
        if (e && e->actions.Contains(op.action)) {
          ++count;
        }
      }
      return g_variant_new_int32(count);
    }
    if (key == "Id") {
      return g_variant_new_int32(self.appId);
    }
    if (key == "ToolkitName") {
      return g_variant_new_string("Dune");
    }
    if (key == "AtspiVersion") {
      return g_variant_new_string("2.1");
    }
    if (key == "Locale") {
      return g_variant_new_string("C");
    }
    return g_variant_new_string(Version.data());
  }
  static gboolean Set(GDBusConnection *, const gchar *, const gchar *, const gchar *, const gchar *property,
                      GVariant *value, GError **, gpointer data) {
    if (!g_str_equal(property, "Id")) {
      return FALSE;
    }
    static_cast<LinuxBridge *>(data)->appId = g_variant_get_int32(value);
    return TRUE;
  }
  GVariant *Reply(const char *path, std::string_view method, GVariant *args) {
    auto e = Find(path);
    if (!e && !g_str_equal(path, Root)) {
      return nullptr;
    }
    const auto role = e ? RoleFor(e->role) : Role{ 75, "application" };
    if (method == "GetRole") {
      return g_variant_new("(u)", role.number);
    }
    if (method == "GetRoleName" || method == "GetLocalizedRoleName") {
      return g_variant_new("(s)", role.name);
    }
    if (method == "GetLocale") {
      return g_variant_new("(s)", "C");
    }
    if (method == "GetApplicationBusAddress") {
      return g_variant_new("(s)", "");
    }
    if (method == "GetApplication") {
      return g_variant_new("((so))", name.c_str(), Root);
    }
    if (method == "GetIndexInParent") {
      return g_variant_new("(i)", e ? static_cast<gint>(e - items.data()) : -1);
    }
    if (method == "GetChildAtIndex") {
      gint index;
      g_variant_get(args, "(i)", &index);
      if (e || index < 0 || static_cast<std::size_t>(index) >= paths.size()) {
        return nullptr;
      }
      return g_variant_new("((so))", name.c_str(), paths[index].c_str());
    }
    if (method == "GetChildren") {
      GVariantBuilder list;
      g_variant_builder_init(&list, G_VARIANT_TYPE("a(so)"));
      if (!e) {
        for (const auto &child : paths) {
          g_variant_builder_add(&list, "(so)", name.c_str(), child.c_str());
        }
      }
      return g_variant_new("(a(so))", &list);
    }
    if (method == "GetInterfaces") {
      const char *names[]{ Accessible, e ? Component : Application, e ? Action : nullptr, nullptr };
      return g_variant_new("(^as)", names);
    }
    if (method == "GetAttributes") {
      return g_variant_new("(a{ss})", nullptr);
    }
    if (method == "GetRelationSet") {
      return g_variant_new("(a(ua(so)))", nullptr);
    }
    if (method == "GetState") {
      guint32 flags = (1u << 25) | (1u << 30);
      if (!e || !e->disabled) {
        flags |= (1u << 8) | (1u << 24);
      }
      if (e && e->actions.Contains(GUIAction::Focus)) {
        flags |= 1u << 11;
      }
      if (e && e->focused) {
        flags |= 1u << 12;
      }
      if (e && e->pressed) {
        flags |= 1u << 20;
      }
      if (e && e->role == GUIRole::Dialog) {
        flags |= 1u << 16;
      }
      if (e && e->expanded) {
        flags |= 1u << 10;
      }
      if (e && e->selected) {
        flags |= 1u << 23;
        if (role.number == 7 || role.number == 44) {
          flags |= 1u << 4;
        }
      }
      guint32 words[]{ flags, 0 };
      return g_variant_new("(@au)",
                           g_variant_new_fixed_array(G_VARIANT_TYPE_UINT32, words, 2, sizeof(guint32)));
    }
    if (!e) {
      return nullptr;
    }
    const auto &r = e->bounds;
    const auto px = [](float v) { return static_cast<gint>(std::lround(v)); };
    if (method == "GetSize") {
      return g_variant_new("(ii)", px(r.width), px(r.height));
    }
    if (method == "GetLayer") {
      return g_variant_new("(u)", 3u);
    }
    if (method == "GetAlpha") {
      return g_variant_new("(d)", 1.);
    }
    if (method == "GetExtents" || method == "GetPosition" || method == "Contains") {
      guint mode;
      gint x = 0, y = 0;
      if (method == "Contains") {
        g_variant_get(args, "(iiu)", &x, &y, &mode);
      } else {
        g_variant_get(args, "(u)", &mode);
      }
      // The compositor may intentionally withhold global coordinates.
      if (mode != 1 && mode != 2) {
        return nullptr;
      }
      if (method == "Contains") {
        return g_variant_new("(b)", r.Contains({ static_cast<float>(x), static_cast<float>(y) }));
      }
      if (method == "GetPosition") {
        return g_variant_new("(ii)", px(r.x), px(r.y));
      }
      return g_variant_new("((iiii))", px(r.x), px(r.y), px(r.width), px(r.height));
    }
    auto queue = actions.lock();
    if (method == "GrabFocus") {
      return g_variant_new("(b)", queue && queue->Send(*e, GUIAction::Focus));
    }
    if (method == "GetActions") {
      GVariantBuilder list;
      g_variant_builder_init(&list, G_VARIANT_TYPE("a(sss)"));
      for (auto op : Operations) {
        if (e->actions.Contains(op.action)) {
          g_variant_builder_add(&list, "(sss)", op.name, op.name, "");
        }
      }
      return g_variant_new("(a(sss))", &list);
    }
    if (!g_variant_is_of_type(args, G_VARIANT_TYPE("(i)"))) {
      return nullptr;
    }
    gint index;
    g_variant_get(args, "(i)", &index);
    if (index < 0) {
      return nullptr;
    }
    for (auto op : Operations) {
      if (!e->actions.Contains(op.action) || index--) {
        continue;
      }
      if (method == "DoAction") {
        return g_variant_new("(b)", queue && queue->Send(*e, op.action));
      }
      return g_variant_new("(s)", method == "GetKeyBinding" ? "" : op.name);
    }
    return nullptr;
  }
  static void Call(GDBusConnection *, const gchar *, const gchar *path, const gchar *, const gchar *method,
                   GVariant *args, GDBusMethodInvocation *request, gpointer data) {
    auto &self = *static_cast<LinuxBridge *>(data);
    if (auto reply = self.Reply(path, method, args)) {
      g_dbus_method_invocation_return_value(request, reply);
    } else {
      g_dbus_method_invocation_return_error_literal(request, G_DBUS_ERROR, G_DBUS_ERROR_NOT_SUPPORTED,
                                                    "Unavailable GUI accessibility request");
    }
  }
  static gchar **Enumerate(GDBusConnection *, const gchar *, const gchar *, gpointer data) {
    auto &self = *static_cast<LinuxBridge *>(data);
    auto **list = g_new0(gchar *, self.paths.size() + 2);
    list[0] = g_strdup("root");
    for (std::size_t i = 0; i < self.paths.size(); ++i) {
      list[i + 1] = g_path_get_basename(self.paths[i].c_str());
    }
    return list;
  }
  static GDBusInterfaceInfo **Inspect(GDBusConnection *, const gchar *, const gchar *, const gchar *node,
                                      gpointer data) {
    auto &self = *static_cast<LinuxBridge *>(data);
    if (!node) {
      return g_new0(GDBusInterfaceInfo *, 1);
    }
    bool root = g_str_equal(node, "root");
    if (!root && !self.indices.contains(std::string(Base) + "/" + node)) {
      return nullptr;
    }
    auto **list = g_new0(GDBusInterfaceInfo *, 4);
    list[0] = g_dbus_interface_info_ref(self.info->interfaces[0]);
    list[1] = g_dbus_interface_info_ref(self.info->interfaces[root ? 1 : 2]);
    if (!root) {
      list[2] = g_dbus_interface_info_ref(self.info->interfaces[3]);
    }
    return list;
  }
  static const GDBusInterfaceVTable *Dispatch(GDBusConnection *, const gchar *, const gchar *, const gchar *,
                                              const gchar *, gpointer *output, gpointer data) {
    static const GDBusInterfaceVTable table{ Call, Property, Set, {} };
    *output = data;
    return &table;
  }
  bool Register() {
    static const GDBusSubtreeVTable tree{ Enumerate, Inspect, Dispatch, {} };
    g_main_context_push_thread_default(context);
    registration = g_dbus_connection_register_subtree(
        bus, Base, &tree, G_DBUS_SUBTREE_FLAGS_DISPATCH_TO_UNENUMERATED_NODES, this, nullptr, nullptr);
    g_main_context_pop_thread_default(context);
    return registration != 0;
  }
  bool Attach();
};
} // namespace dune::detail::at_spi
