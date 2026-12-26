#include "Tray.hpp"

#ifdef DUNE_WINDOW_PORTAL
#include "StatusMenu.hpp"

namespace dune::detail {
namespace {
constexpr auto Watcher = "org.kde.StatusNotifierWatcher";
constexpr auto WatcherPath = "/StatusNotifierWatcher";
constexpr auto ItemPath = "/StatusNotifierItem";
constexpr auto MenuPath = "/Menu";

// Both protocols are display-independent. A StatusNotifierHost presents the icon and
// consumes the exported DBusMenu itself, without attaching a widget to a Dune window.
constexpr auto Interfaces = R"xml(
<node>
  <interface name="org.kde.StatusNotifierItem">
    <property name="Category" type="s" access="read"/>
    <property name="Id" type="s" access="read"/>
    <property name="Title" type="s" access="read"/>
    <property name="Status" type="s" access="read"/>
    <property name="WindowId" type="i" access="read"/>
    <property name="IconName" type="s" access="read"/>
    <property name="IconPixmap" type="a(iiay)" access="read"/>
    <property name="ToolTip" type="(sa(iiay)ss)" access="read"/>
    <property name="Menu" type="o" access="read"/>
    <property name="ItemIsMenu" type="b" access="read"/>
    <method name="Activate"><arg type="i"/><arg type="i"/></method>
    <method name="SecondaryActivate"><arg type="i"/><arg type="i"/></method>
    <method name="ContextMenu"><arg type="i"/><arg type="i"/></method>
    <method name="Scroll"><arg type="i"/><arg type="s"/></method>
  </interface>
  <interface name="com.canonical.dbusmenu">
    <property name="Version" type="u" access="read"/>
    <property name="TextDirection" type="s" access="read"/>
    <property name="Status" type="s" access="read"/>
    <property name="IconThemePath" type="as" access="read"/>
    <method name="GetLayout">
      <arg type="i"/><arg type="i"/><arg type="as"/>
      <arg type="u" direction="out"/><arg type="(ia{sv}av)" direction="out"/>
    </method>
    <method name="GetGroupProperties">
      <arg type="ai"/><arg type="as"/><arg type="a(ia{sv})" direction="out"/>
    </method>
    <method name="GetProperty">
      <arg type="i"/><arg type="s"/><arg type="v" direction="out"/>
    </method>
    <method name="Event"><arg type="i"/><arg type="s"/><arg type="v"/><arg type="u"/></method>
    <method name="EventGroup"><arg type="a(isvu)"/><arg type="ai" direction="out"/></method>
    <method name="AboutToShow"><arg type="i"/><arg type="b" direction="out"/></method>
    <method name="AboutToShowGroup">
      <arg type="ai"/><arg type="ai" direction="out"/><arg type="ai" direction="out"/>
    </method>
  </interface>
</node>
)xml";

struct StatusItem final : TrayPeer {
  StatusItem(std::uint64_t id, const Menu &menu)
      : TrayPeer(id), model(menu, [](CommandId command) { return FindCommand(command); }) {}
  GDBusConnection *bus{};
  guint itemObject{}, menuObject{};
  std::string name = "Dune-" + std::to_string(id);
  std::string tooltip;
  Size2u size{};
  std::vector<guint8> argb;
  StatusMenu model;
  GMainContext *context = g_main_context_new();
  bool registered{};

  ~StatusItem() override {
    registered = false;
    if (bus) {
      if (itemObject) {
        g_dbus_connection_unregister_object(bus, itemObject);
      }
      if (menuObject) {
        g_dbus_connection_unregister_object(bus, menuObject);
      }
      // The watcher unregisters our unique bus name when this private connection closes.
      g_dbus_connection_close(bus, nullptr, nullptr, nullptr);
      g_object_unref(bus);
    }
    g_main_context_unref(context);
  }

  bool Pump() override {
    for (unsigned i = 0; i < 32 && g_main_context_iteration(context, FALSE); ++i) {
    }
    return true;
  }

  GVariant *Pixmap() const {
    GVariantBuilder pixels;
    g_variant_builder_init(&pixels, G_VARIANT_TYPE("a(iiay)"));
    g_variant_builder_add(&pixels, "(ii@ay)", static_cast<int>(size.x), static_cast<int>(size.y),
                          g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, argb.data(), argb.size(), 1));
    return g_variant_builder_end(&pixels);
  }

  static GVariant *Property(GDBusConnection *, const gchar *, const gchar *path, const gchar *,
                            const gchar *property, GError **, gpointer data) {
    const auto &item = *static_cast<StatusItem *>(data);
    const std::string_view key{ property };
    if (g_str_equal(path, MenuPath)) {
      if (key == "Version") {
        return g_variant_new_uint32(3);
      }
      if (key == "IconThemePath") {
        return g_variant_new_strv(nullptr, 0);
      }
      return g_variant_new_string(key == "TextDirection" ? "ltr" : "normal");
    }
    if (key == "IconPixmap") {
      return item.Pixmap();
    }
    if (key == "Menu") {
      return g_variant_new_object_path(item.menuObject ? MenuPath : "/NO_DBUSMENU");
    }
    if (key == "WindowId") {
      return g_variant_new_int32(0);
    }
    if (key == "ItemIsMenu") {
      return g_variant_new_boolean(FALSE);
    }
    if (key == "ToolTip") {
      return g_variant_new("(s@a(iiay)ss)", "", item.Pixmap(), item.tooltip.c_str(), "");
    }
    if (key == "Id") {
      return g_variant_new_string(item.name.c_str());
    }
    if (key == "Category") {
      return g_variant_new_string("ApplicationStatus");
    }
    if (key == "Status") {
      return g_variant_new_string("Active");
    }
    return g_variant_new_string(key == "Title" ? item.tooltip.c_str() : "");
  }

  static void Call(GDBusConnection *, const gchar *, const gchar *path, const gchar *, const gchar *method,
                   GVariant *arguments, GDBusMethodInvocation *request, gpointer data) {
    const auto &item = *static_cast<StatusItem *>(data);
    try {
      if (g_str_equal(path, MenuPath)) {
        const StatusMenu::Activate select = [](CommandId command) {
          (void)InvokeApplicationCommand(command);
        };
        if (auto *reply = item.model.Call(method, arguments, item.registered ? select : nullptr)) {
          g_dbus_method_invocation_return_value(request, reply);
        } else {
          g_dbus_method_invocation_return_error_literal(request, G_DBUS_ERROR, G_DBUS_ERROR_INVALID_ARGS,
                                                        "Invalid menu request");
        }
        return;
      }
      if (item.registered && !g_str_equal(method, "Scroll")) {
        const auto button = g_str_equal(method, "Activate")            ? MouseButton::Left
                            : g_str_equal(method, "SecondaryActivate") ? MouseButton::Middle
                                                                       : MouseButton::Right;
        EmitGlobal(EventTrayClick{ item.id, button });
      }
      g_dbus_method_invocation_return_value(request, nullptr);
    } catch (...) {
      g_dbus_method_invocation_return_error_literal(request, G_DBUS_ERROR, G_DBUS_ERROR_FAILED,
                                                    "Tray dispatch failed");
    }
  }

  Status Connect(bool hasMenu) {
    g_autofree char *address = g_dbus_address_get_for_bus_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
    if (!address) {
      return Unsupported("Session bus");
    }
    constexpr auto flags = static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                                             G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION);
    bus = g_dbus_connection_new_for_address_sync(address, flags, nullptr, nullptr, nullptr);
    if (!bus) {
      return Unsupported("Session bus");
    }
    g_dbus_connection_set_exit_on_close(bus, FALSE);
    g_autoptr(GVariant) host = g_dbus_connection_call_sync(
        bus, Watcher, WatcherPath, "org.freedesktop.DBus.Properties", "Get",
        g_variant_new("(ss)", Watcher, "IsStatusNotifierHostRegistered"), G_VARIANT_TYPE("(v)"),
        G_DBUS_CALL_FLAGS_NO_AUTO_START, 1500, nullptr, nullptr);
    if (!host) {
      return Unsupported("StatusNotifierWatcher");
    }
    g_autoptr(GVariant) available = nullptr;
    g_variant_get(host, "(v)", &available);
    if (!g_variant_is_of_type(available, G_VARIANT_TYPE_BOOLEAN) || !g_variant_get_boolean(available)) {
      return Unsupported("StatusNotifierHost");
    }

    static const GDBusInterfaceVTable table{ Call, Property, nullptr, {} };
    g_autoptr(GDBusNodeInfo) node = g_dbus_node_info_new_for_xml(Interfaces, nullptr);
    if (!node) {
      return PlatformError("Cannot load tray protocol");
    }
    itemObject =
        g_dbus_connection_register_object(bus, ItemPath, node->interfaces[0], &table, this, nullptr, nullptr);
    if (hasMenu) {
      menuObject = g_dbus_connection_register_object(bus, MenuPath, node->interfaces[1], &table, this,
                                                     nullptr, nullptr);
    }
    if (!itemObject || (hasMenu && !menuObject)) {
      return PlatformError("Cannot export tray icon or menu");
    }
    // A watcher may query our properties before acknowledging registration.
    bool finished = false;
    auto complete = [&](GAsyncResult *result) {
      g_autoptr(GVariant) reply = g_dbus_connection_call_finish(bus, result, nullptr);
      registered = reply != nullptr;
      finished = true;
    };
    g_dbus_connection_call(
        bus, Watcher, WatcherPath, Watcher, "RegisterStatusNotifierItem", g_variant_new("(s)", ItemPath),
        G_VARIANT_TYPE("()"), G_DBUS_CALL_FLAGS_NO_AUTO_START, 1500, nullptr,
        [](GObject *, GAsyncResult *result, gpointer data) {
          (*static_cast<decltype(complete) *>(data))(result);
        },
        &complete);
    while (!finished) {
      g_main_context_iteration(context, TRUE);
    }
    if (!registered) {
      return PlatformError("Tray host rejected the status item");
    }
    return {};
  }
};
} // namespace

std::expected<std::unique_ptr<TrayPeer>, Error> RegisterTray(std::uint64_t id, const CommandIcon &icon,
                                                             std::string_view tooltip, const Menu &menu) {
  auto item = std::make_unique<StatusItem>(id, menu);
  item->tooltip = tooltip;
  item->size = icon.size;
  item->argb.reserve(icon.pixels.size() * 4);
  for (auto color : icon.pixels) {
    item->argb.insert(item->argb.end(), { color.a, color.r, color.g, color.b });
  }

  g_main_context_push_thread_default(item->context);
  struct PopContext {
    GMainContext *context;
    ~PopContext() {
      g_main_context_pop_thread_default(context);
    }
  } pop{ item->context };
  auto status = item->Connect(!menu.empty());
  if (!status) {
    return std::unexpected(status.error());
  }
  return item;
}
} // namespace dune::detail
#else
namespace dune::detail {
std::expected<std::unique_ptr<TrayPeer>, Error> RegisterTray(std::uint64_t, const CommandIcon &,
                                                             std::string_view, const Menu &) {
  return Unsupported("StatusNotifierItem without GIO");
}
} // namespace dune::detail
#endif
