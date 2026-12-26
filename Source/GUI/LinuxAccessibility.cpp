#include "AccessibilityProtocol.hpp"

namespace dune::detail {
bool at_spi::LinuxBridge::Attach() {
  if (!info) {
    return false;
  }
  auto session = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
  if (!session) {
    return false;
  }
  auto address = g_dbus_connection_call_sync(session, "org.a11y.Bus", "/org/a11y/bus", "org.a11y.Bus",
                                             "GetAddress", nullptr, G_VARIANT_TYPE("(s)"),
                                             G_DBUS_CALL_FLAGS_NONE, 1000, nullptr, nullptr);
  g_object_unref(session);
  if (!address) {
    return false;
  }
  const gchar *location;
  g_variant_get(address, "(&s)", &location);
  bus = g_dbus_connection_new_for_address_sync(
      location,
      static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                        G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
      nullptr, nullptr, nullptr);
  g_variant_unref(address);
  if (!bus) {
    return false;
  }
  name = g_dbus_connection_get_unique_name(bus);
  if (!Register()) {
    return false;
  }
  auto reply = g_dbus_connection_call_sync(
      bus, Registry, Root, Socket, "Embed", g_variant_new("((so))", name.c_str(), Root),
      G_VARIANT_TYPE("((so))"), G_DBUS_CALL_FLAGS_NONE, 1000, nullptr, nullptr);
  if (!reply) {
    return false;
  }
  const gchar *host, *path;
  g_variant_get(reply, "((&s&o))", &host, &path);
  parentName = host;
  parentPath = path;
  g_variant_unref(reply);
  return true;
}

std::expected<std::unique_ptr<GUIBridge>, Error> OpenGUIBridge(Window &,
                                                               const std::shared_ptr<GUIActions> &actions) {
  auto bridge = std::make_unique<at_spi::LinuxBridge>();
  bridge->actions = actions;
  if (!bridge->Attach()) {
    return std::unexpected(
        Error{ ErrorCode::Unsupported, "Cannot register with the AT-SPI accessibility bus" });
  }
  return bridge;
}
} // namespace dune::detail
