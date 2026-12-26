#include "../Source/GUI/AccessibilityProtocol.hpp"
#include "GUIReplay.hpp"

#include <sys/socket.h>

using namespace replay;
using namespace dune::detail::at_spi;

namespace {
// A connected pair exercises the real GDBus subtree, marshaling and private main context.
// The test never joins a desktop bus or contacts a running assistive application.
GDBusConnection *Connect(int descriptor) {
  g_autoptr(GSocket) socket = g_socket_new_from_fd(descriptor, nullptr);
  CHECK(socket);
  g_autoptr(GSocketConnection) stream = g_socket_connection_factory_create_connection(socket);
  auto *connection = g_dbus_connection_new_sync(G_IO_STREAM(stream), nullptr, G_DBUS_CONNECTION_FLAGS_NONE,
                                                nullptr, nullptr, nullptr);
  CHECK(connection);
  return connection;
}
struct Response {
  bool done{};
  GVariant *value{};
};
} // namespace

int main() {
  int descriptors[2];
  CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, descriptors) == 0);
  LinuxBridge bridge;
  bridge.name = ":1.19";
  bridge.bus = Connect(descriptors[0]);
  g_autoptr(GDBusConnection) client = Connect(descriptors[1]);
  CHECK(bridge.info && bridge.Register());
  auto actions = std::make_shared<dune::detail::GUIActions>();
  bridge.actions = actions;
  auto call = [&](const char *path, const char *interfaceName, const char *method, GVariant *args,
                  const char *signature) {
    Response state;
    auto complete = [](GObject *object, GAsyncResult *result, gpointer data) {
      auto &state = *static_cast<Response *>(data);
      state.value = g_dbus_connection_call_finish(G_DBUS_CONNECTION(object), result, nullptr);
      state.done = true;
    };
    g_main_context_push_thread_default(bridge.context);
    g_dbus_connection_call(client, nullptr, path, interfaceName, method, args, nullptr,
                           G_DBUS_CALL_FLAGS_NONE, 3000, nullptr, complete, &state);
    while (!state.done) {
      g_main_context_iteration(bridge.context, TRUE);
    }
    g_main_context_pop_thread_default(bridge.context);
    if (!signature) {
      CHECK(!state.value);
    } else {
      CHECK(state.value && g_variant_is_of_type(state.value, G_VARIANT_TYPE(signature)));
    }
    return state.value;
  };
  GUIContext ui;
  bool enabled = false;
  TextBuffer password{ "private" };
  auto submit = [&](bool show) {
    ui.BeginFrame(Frame());
    if (show) {
      ui.Checkbox("Visible", enabled);
    }
    ui.TextField("Secret", password, GUIField::Password);
    ui.Button("Unavailable", { .disabled = true });
    auto frame = ui.EndFrame();
    CHECK(bridge.Publish(frame));
    return frame;
  };
  auto frame = submit(true);
  const auto id = Find(frame, "Visible").id;
  auto box = bridge.paths.front();
  auto secret = bridge.paths[1];
  g_autoptr(GVariant) children = call(Root, Accessible, "GetChildren", nullptr, "(a(so))");
  g_autoptr(GVariant) list = g_variant_get_child_value(children, 0);
  CHECK(g_variant_n_children(list) == 3);
  g_autoptr(GVariant) role = call(box.c_str(), Accessible, "GetRole", nullptr, "(u)");
  guint number;
  g_variant_get(role, "(u)", &number);
  CHECK(number == 7);
  g_autoptr(GVariant) name = call(box.c_str(), "org.freedesktop.DBus.Properties", "Get",
                                  g_variant_new("(ss)", Accessible, "Name"), "(v)");
  g_autoptr(GVariant) inner = nullptr;
  g_variant_get(name, "(v)", &inner);
  CHECK(g_str_equal(g_variant_get_string(inner, nullptr), "Visible"));
  g_autoptr(GVariant) description = call(secret.c_str(), "org.freedesktop.DBus.Properties", "Get",
                                         g_variant_new("(ss)", Accessible, "Description"), "(v)");
  g_autoptr(GVariant) hidden = nullptr;
  g_variant_get(description, "(v)", &hidden);
  CHECK(g_str_equal(g_variant_get_string(hidden, nullptr), ""));
  g_autoptr(GVariant) extents =
      call(box.c_str(), Component, "GetExtents", g_variant_new("(u)", 1u), "((iiii))");
  gint x, y, w, h;
  g_variant_get(extents, "((iiii))", &x, &y, &w, &h);
  CHECK(!x && !y && w == 640 && h == frame.elements.front().bounds.height);
  call(box.c_str(), Component, "GetExtents", g_variant_new("(u)", 0u), nullptr);
  g_autoptr(GVariant) available = call(box.c_str(), Action, "GetActions", nullptr, "(a(sss))");
  g_autoptr(GVariant) focus = call(box.c_str(), Component, "GrabFocus", nullptr, "(b)");
  g_autoptr(GVariant) click = call(box.c_str(), Action, "DoAction", g_variant_new("(i)", 0), "(b)");
  call(bridge.paths.back().c_str(), Action, "DoAction", g_variant_new("(i)", 0), nullptr);
  CHECK(actions->requests.size() == 2 && !enabled);
  for (auto request : actions->requests) {
    CHECK(request.id == id && ui.Perform(id, request.action));
  }
  CHECK(submit(true).focus == id && enabled);
  g_autoptr(GVariant) states = call(box.c_str(), Accessible, "GetState", nullptr, "(au)");
  g_autoptr(GVariant) flags = g_variant_get_child_value(states, 0);
  guint checked;
  g_variant_get_child(flags, 0, "u", &checked);
  CHECK((checked & (1u << 4)) && (checked & (1u << 12)));
  submit(false);
  call(box.c_str(), Action, "DoAction", g_variant_new("(i)", 0), nullptr);
  CHECK(actions->requests.size() == 2);
}
