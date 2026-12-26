#include "Commands.hpp"

#include <cstring>
#include <gtk/gtk.h>
#ifdef GDK_WINDOWING_X11
#include <gdk/gdkx.h>
#undef Status
#endif

namespace dune::detail {
#ifdef GDK_WINDOWING_X11
struct NativeMenu {
  GtkWidget *menu = gtk_menu_new();
  CommandId selected{};
  bool cancelled{};
  bool failed{};

  NativeMenu() {
    g_object_ref_sink(menu);
  }
  ~NativeMenu() {
    gtk_widget_destroy(menu);
    g_object_unref(menu);
  }
  NativeMenu(const NativeMenu &) = delete;
  NativeMenu &operator=(const NativeMenu &) = delete;

  static void Select(GtkMenuItem *item, gpointer data) {
    auto *id = static_cast<CommandId *>(g_object_get_data(G_OBJECT(item), "dune-command"));
    static_cast<NativeMenu *>(data)->selected = *id;
  }

  static gboolean Tick(gpointer data) noexcept {
    auto &popup = *static_cast<NativeMenu *>(data);
    try {
      Pump(false, Clock::now());
    } catch (...) {
      popup.failed = true;
    }
    return G_SOURCE_CONTINUE;
  }

  void Fill(GtkWidget *parent, const Menu &items, WindowPeer &owner) {
    for (const auto &entry : items) {
      GtkWidget *item{};
      if (entry.command) {
        const auto &command = *FindCommand(entry.command, &owner);
        if (command.checked || command.radioGroup) {
          item = gtk_check_menu_item_new();
          gtk_check_menu_item_set_draw_as_radio(GTK_CHECK_MENU_ITEM(item), command.radioGroup != 0);
          gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(item), command.checked);
        } else {
          item = gtk_menu_item_new();
        }
        auto *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        if (!command.icon.pixels.empty()) {
          const auto size = command.icon.size;
          static_assert(sizeof(Color) == 4);
          g_autoptr(GBytes) bytes = g_bytes_new(command.icon.pixels.data(), command.icon.pixels.size() * 4);
          g_autoptr(GdkPixbuf) pixels =
              gdk_pixbuf_new_from_bytes(bytes, GDK_COLORSPACE_RGB, TRUE, 8, size.x, size.y, size.x * 4);
          gtk_container_add(GTK_CONTAINER(row), gtk_image_new_from_pixbuf(pixels));
        }
        gtk_container_add(GTK_CONTAINER(row), gtk_label_new(command.label.c_str()));
        gtk_container_add(GTK_CONTAINER(item), row);
        atk_object_set_name(gtk_widget_get_accessible(item), command.label.c_str());
        gtk_widget_set_sensitive(item, command.enabled);
        auto *id = g_new(CommandId, 1);
        *id = command.id;
        g_object_set_data_full(G_OBJECT(item), "dune-command", id, g_free);
        g_signal_connect(item, "activate", G_CALLBACK(Select), this);
      } else if (entry.children.empty()) {
        item = gtk_separator_menu_item_new();
      } else {
        item = gtk_menu_item_new_with_label(entry.label.c_str());
        auto *nested = gtk_menu_new();
        gtk_menu_item_set_submenu(GTK_MENU_ITEM(item), nested);
        Fill(nested, entry.children, owner);
      }
      gtk_menu_shell_append(GTK_MENU_SHELL(parent), item);
      gtk_widget_show_all(item);
    }
  }
};

bool SupportsGtkPopup(const WindowPeer &owner) {
  // Avoid initializing GTK during routine capability queries. Once initialized,
  // both display connections must identify the same X server.
  auto *display = gdk_display_get_default();
  return !display || (GDK_IS_X11_DISPLAY(display) && !gdk_display_is_closed(display) &&
                      std::strcmp(DisplayString(std::get<X11Handle>(owner.Handle()).display),
                                  gdk_display_get_name(display)) == 0);
}

void CancelGtkPopup(WindowPeer &owner) {
  if (auto popup = std::move(owner.popup)) {
    popup->cancelled = true;
    gtk_menu_popdown(GTK_MENU(popup->menu));
  }
}

Status GtkPopup(WindowPeer &owner, const Menu &menu, Point2f position) {
  if (owner.popup) {
    return std::unexpected(Error{ ErrorCode::InvalidState, "Already tracking a popup" });
  }
  if (!GtkAvailable() || !SupportsGtkPopup(owner)) {
    return Unsupported("GTK popup on this X11 display");
  }
  const auto native = std::get<X11Handle>(owner.Handle());
  auto *display = gdk_display_get_default();
  XSync(native.display, False);
  std::unique_ptr<GdkWindow, decltype(&g_object_unref)> parent{
    gdk_x11_window_foreign_new_for_display(display, native.window), &g_object_unref
  };
  auto *seat = gdk_display_get_default_seat(display);
  auto *pointer = seat ? gdk_seat_get_pointer(seat) : nullptr;
  if (!parent || !pointer) {
    return Unsupported("GTK popup parent or pointer");
  }

  auto popup = std::make_shared<NativeMenu>();
  popup->Fill(popup->menu, menu, owner);
  const int scale = gdk_window_get_scale_factor(parent.get());
  const GdkRectangle anchor{ static_cast<int>(position.x) / scale, static_cast<int>(position.y) / scale, 1,
                             1 };
  // Supply GDK's device explicitly. The triggering pointer event was received by Xlib.
  auto *trigger = gdk_event_new(GDK_BUTTON_RELEASE);
  trigger->button.window = GDK_WINDOW(g_object_ref(parent.get()));
  trigger->button.button = GDK_BUTTON_SECONDARY;
  trigger->button.time = GDK_CURRENT_TIME;
  gdk_event_set_device(trigger, pointer);
  owner.popup = popup;
  gtk_menu_popup_at_rect(GTK_MENU(popup->menu), parent.get(), &anchor, GDK_GRAVITY_NORTH_WEST,
                         GDK_GRAVITY_NORTH_WEST, trigger);
  gdk_event_free(trigger);
  const bool shown = gtk_widget_get_visible(popup->menu);
  const auto timer = g_timeout_add(33, NativeMenu::Tick, popup.get());
  while (!popup->cancelled && !popup->failed && !popup->selected && gtk_widget_get_visible(popup->menu)) {
    g_main_context_iteration(nullptr, TRUE);
  }
  g_source_remove(timer);
  if (popup->cancelled) {
    return {};
  }
  owner.popup.reset();
  if (!shown || popup->failed) {
    return PlatformError("Cannot track GTK menu");
  }
  if (popup->selected) {
    return InvokeCommand(&owner, popup->selected);
  }
  return {};
}
#else
bool SupportsGtkPopup(const WindowPeer &) {
  return false;
}
void CancelGtkPopup(WindowPeer &) {}
Status GtkPopup(WindowPeer &, const Menu &, Point2f) {
  return Unsupported("GTK X11 popup");
}
#endif
} // namespace dune::detail
