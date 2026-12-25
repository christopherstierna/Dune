#include "Dialogs.hpp"

#ifdef DUNE_WINDOW_PORTAL
#include "PortalResponse.hpp"

#include <cstdio>
#include <stdexcept>

namespace dune::detail {
namespace {
constexpr auto Service = "org.freedesktop.portal.Desktop";
constexpr auto Desktop = "/org/freedesktop/portal/desktop";
constexpr auto Chooser = "org.freedesktop.portal.FileChooser";

struct Context {
  GMainContext *context = g_main_context_new();
  Context() {
    g_main_context_push_thread_default(context);
  }
  ~Context() {
    g_main_context_pop_thread_default(context);
    g_main_context_unref(context);
  }
};

GVariant *Options(Dialog kind, const FileDialogOptions &options) {
  GVariantBuilder dict;
  g_variant_builder_init(&dict, G_VARIANT_TYPE_VARDICT);
  if (kind == Dialog::Multiple) {
    g_variant_builder_add(&dict, "{sv}", "multiple", g_variant_new_boolean(TRUE));
  }
  if (kind == Dialog::Directory) {
    g_variant_builder_add(&dict, "{sv}", "directory", g_variant_new_boolean(TRUE));
  }
  if (!options.initialDirectory.empty()) {
    g_variant_builder_add(&dict, "{sv}", "current_folder",
                          g_variant_new_bytestring(options.initialDirectory.c_str()));
  }
  if (!options.suggestedName.empty()) {
    g_variant_builder_add(&dict, "{sv}", "current_name", g_variant_new_string(options.suggestedName.c_str()));
  }
  if (!options.filters.empty()) {
    GVariantBuilder groups;
    g_variant_builder_init(&groups, G_VARIANT_TYPE("a(sa(us))"));
    for (const auto &filter : options.filters) {
      GVariantBuilder patterns;
      g_variant_builder_init(&patterns, G_VARIANT_TYPE("a(us)"));
      for (const auto &extension : filter.extensions) {
        g_variant_builder_add(&patterns, "(us)", 0u, ("*." + extension).c_str());
      }
      g_variant_builder_add(&groups, "(sa(us))", filter.name.c_str(), &patterns);
    }
    g_variant_builder_add(&dict, "{sv}", "filters", g_variant_builder_end(&groups));
  }
  return g_variant_builder_end(&dict);
}

struct Request {
  GDBusConnection *bus;
  const char *path{};
  GVariant *response{};
  guint subscription{};
  ~Request() {
    if (subscription) {
      g_dbus_connection_signal_unsubscribe(bus, subscription);
    }
    if (response) {
      g_variant_unref(response);
    }
  }

  static void Reply(GDBusConnection *, const gchar *, const gchar *object, const gchar *, const gchar *,
                    GVariant *parameters, gpointer data) {
    auto &request = *static_cast<Request *>(data);
    if (request.path && !request.response && g_str_equal(object, request.path)) {
      request.response = g_variant_ref(parameters);
    }
  }
};
} // namespace

DialogResult NativeDialog(NativeHandle owner, Dialog kind, const FileDialogOptions &options) {
  // A private context queues fast replies during the method call. Dispatch only
  // after obtaining the actual object path, and never run an embedding app's loop.
  Context context;
  // Do not change the embedding process's shared bus or exit on its disconnection.
  g_autofree char *address = g_dbus_address_get_for_bus_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
  if (!address) {
    return Unsupported("Session bus");
  }
  constexpr auto flags = static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                                           G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION);
  g_autoptr(GDBusConnection) bus =
      g_dbus_connection_new_for_address_sync(address, flags, nullptr, nullptr, nullptr);
  if (!bus) {
    return Unsupported("Session bus");
  }
  g_dbus_connection_set_exit_on_close(bus, FALSE);
  g_autoptr(GDBusProxy) proxy = g_dbus_proxy_new_sync(bus, G_DBUS_PROXY_FLAGS_NONE, nullptr, Service, Desktop,
                                                      Chooser, nullptr, nullptr);
  if (!proxy) {
    return Unsupported("File chooser portal");
  }
  g_autofree char *serviceOwner = g_dbus_proxy_get_name_owner(proxy);
  g_autoptr(GVariant) version = g_dbus_proxy_get_cached_property(proxy, "version");
  if (!serviceOwner || !version || !g_variant_is_of_type(version, G_VARIANT_TYPE_UINT32) ||
      (kind == Dialog::Directory && g_variant_get_uint32(version) < 3)) {
    return Unsupported("Requested file chooser portal operation");
  }
  Request request{ g_dbus_proxy_get_connection(proxy) };
  request.subscription = g_dbus_connection_signal_subscribe(
      request.bus, serviceOwner, "org.freedesktop.portal.Request", "Response", nullptr, nullptr,
      G_DBUS_SIGNAL_FLAGS_NONE, Request::Reply, &request, nullptr);

  if (!request.subscription) {
    return PlatformError("Cannot subscribe to the portal response");
  }
  char parent[32]{};
  if (auto *x11 = std::get_if<X11Handle>(&owner)) {
    std::snprintf(parent, sizeof(parent), "x11:%lx", x11->window);
  }
  g_autoptr(GError) error = nullptr;
  g_autoptr(GVariant) handle = g_dbus_proxy_call_sync(
      proxy, kind == Dialog::Save ? "SaveFile" : "OpenFile",
      g_variant_new("(ss@a{sv})", parent, options.title.c_str(), Options(kind, options)),
      G_DBUS_CALL_FLAGS_NONE, -1, nullptr, &error);
  if (!handle || !g_variant_is_of_type(handle, G_VARIANT_TYPE("(o)"))) {
    if (g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_METHOD) ||
        g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_SERVICE_UNKNOWN)) {
      return Unsupported("File chooser portal");
    }
    return PlatformError(error ? error->message : "Invalid desktop portal handle");
  }
  g_variant_get(handle, "(&o)", &request.path);
  // Keep the native connection responsive to compositor pings and selection
  // requests during a long modal wait. Only the application drains Dune's FIFO.
  g_autoptr(GSource) tick = g_timeout_source_new(50);
  g_source_set_callback(tick, [](gpointer) -> gboolean { return G_SOURCE_CONTINUE; }, nullptr, nullptr);
  g_source_attach(tick, context.context);
  while (!request.response) {
    g_main_context_iteration(context.context, TRUE);
    g_autofree char *current = g_dbus_proxy_get_name_owner(proxy);
    if (!current || !g_str_equal(current, serviceOwner) || g_dbus_connection_is_closed(request.bus)) {
      return PlatformError("File chooser portal disconnected");
    }
    if (!request.response) {
      try {
        Pump(false, Clock::now());
      } catch (const std::runtime_error &failure) {
        return PlatformError(failure.what());
      }
    }
  }
  return SelectionFromResponse(request.response);
}
} // namespace dune::detail
#else
namespace dune::detail {
DialogResult NativeDialog(NativeHandle, Dialog, const FileDialogOptions &) {
  return Unsupported("File chooser portal");
}
} // namespace dune::detail
#endif
