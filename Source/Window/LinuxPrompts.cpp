#include "Prompts.hpp"

#ifdef DUNE_WINDOW_GTK
#include <cstring>
#include <gtk/gtk.h>
#ifdef DUNE_WINDOW_GTK_PRINT
#include <gtk/gtkunixprint.h>
#endif
#if defined(DUNE_WINDOW_GTK_X11) && defined(GDK_WINDOWING_X11)
#include <gdk/gdkx.h>
#endif

namespace dune::detail {
bool GtkAvailable() {
  // GTK's display initialization is process-wide. Do not retry a failed init,
  // change the host's locale or pass GTK the command line.
  static const bool ready = [] {
    if (!gdk_display_get_default()) {
      gtk_disable_setlocale();
    }
    return gtk_init_check(nullptr, nullptr) != FALSE;
  }();
  return ready && gdk_display_get_default() && !gdk_display_is_closed(gdk_display_get_default());
}

namespace {
GtkMessageType Style(MessageKind kind) {
  switch (kind) {
  case MessageKind::Warning:
    return GTK_MESSAGE_WARNING;
  case MessageKind::Error:
    return GTK_MESSAGE_ERROR;
  case MessageKind::Question:
    return GTK_MESSAGE_QUESTION;
  case MessageKind::Information:
    return GTK_MESSAGE_INFO;
  }
  return GTK_MESSAGE_OTHER;
}

GtkWidget *Message(const MessageOptions &options, MessageKind kind = MessageKind::Information) {
  auto *widget = gtk_message_dialog_new(nullptr, GTK_DIALOG_MODAL, Style(kind), GTK_BUTTONS_NONE, nullptr);
  gtk_window_set_title(GTK_WINDOW(widget), options.title.c_str());
  // A long message or list of credits must leave room for the actions.
  auto *scroll = gtk_scrolled_window_new(nullptr, nullptr);
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroll), 260);
  gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroll), TRUE);
  gtk_widget_set_size_request(scroll, 360, -1);
  auto *label = gtk_label_new(nullptr);
  if (options.title.empty()) {
    gtk_label_set_text(GTK_LABEL(label), options.message.c_str());
  } else {
    const auto body = options.title + "\n\n" + options.message;
    gtk_label_set_text(GTK_LABEL(label), body.c_str());
    auto *attributes = pango_attr_list_new();
    auto *heading = pango_attr_weight_new(PANGO_WEIGHT_BOLD);
    heading->end_index = static_cast<guint>(options.title.size());
    pango_attr_list_insert(attributes, heading);
    gtk_label_set_attributes(GTK_LABEL(label), attributes);
    pango_attr_list_unref(attributes);
  }
  gtk_label_set_line_wrap(GTK_LABEL(label), TRUE);
  gtk_label_set_line_wrap_mode(GTK_LABEL(label), PANGO_WRAP_WORD_CHAR);
  gtk_label_set_xalign(GTK_LABEL(label), 0);
  gtk_container_add(GTK_CONTAINER(scroll), label);
  gtk_container_add(GTK_CONTAINER(gtk_message_dialog_get_message_area(GTK_MESSAGE_DIALOG(widget))), scroll);
  gtk_widget_show_all(scroll);
  return widget;
}

struct Panel {
  explicit Panel(GtkWidget *widget) : dialog(GTK_DIALOG(widget)) {
    g_object_ref_sink(widget);
  }
  Panel(const Panel &) = delete;
  Panel &operator=(const Panel &) = delete;
  ~Panel() {
    gtk_widget_destroy(GTK_WIDGET(dialog));
    g_object_unref(dialog);
  }

  GtkDialog *dialog;
  GtkProgressBar *bar{};
  const ProgressCallback *poll{};
  std::optional<Error> failure;

  // GTK runs the default GLib context. Dune owns a separate connection that
  // must answer pings and serve clipboard requests without draining its FIFO.
  static gboolean Tick(gpointer data) noexcept {
    auto &panel = *static_cast<Panel *>(data);
    try {
      Pump(false, Clock::now());
      if (panel.poll) {
        auto state = PollProgress(*panel.poll);
        if (!state) {
          panel.failure = std::move(state.error());
          gtk_dialog_response(panel.dialog, GTK_RESPONSE_CANCEL);
        } else if (state->finished) {
          gtk_dialog_response(panel.dialog, GTK_RESPONSE_OK);
        } else if (state->fraction) {
          gtk_progress_bar_set_fraction(panel.bar, *state->fraction);
        } else {
          gtk_progress_bar_pulse(panel.bar);
        }
      }
    } catch (...) {
      gtk_dialog_response(panel.dialog, GTK_RESPONSE_NONE);
    }
    return G_SOURCE_CONTINUE;
  }

  std::expected<int, Error> Run([[maybe_unused]] const NativeHandle &owner) {
#if defined(DUNE_WINDOW_GTK_X11) && defined(GDK_WINDOWING_X11)
    // A foreign XID is meaningful only on the same display. Wayland has no
    // foreign surface token here, just as for the portal file chooser.
    auto *display = gtk_widget_get_display(GTK_WIDGET(dialog));
    std::unique_ptr<GdkWindow, decltype(&g_object_unref)> parent{ nullptr, &g_object_unref };
    if (const auto *x11 = std::get_if<X11Handle>(&owner);
        x11 && GDK_IS_X11_DISPLAY(display) &&
        std::strcmp(DisplayString(x11->display), gdk_display_get_name(display)) == 0) {
      XSync(x11->display, False);
      parent.reset(gdk_x11_window_foreign_new_for_display(display, x11->window));
      if (!parent) {
        return PlatformError("Cannot attach GTK dialog to the X11 window");
      }
      gtk_widget_realize(GTK_WIDGET(dialog));
      gdk_window_set_transient_for(gtk_widget_get_window(GTK_WIDGET(dialog)), parent.get());
    }
#endif
    const auto timer = g_timeout_add(33, Tick, this);
    const int response = gtk_dialog_run(dialog);
    g_source_remove(timer);
    if (failure) {
      return std::unexpected(std::move(*failure));
    }
    if (response == GTK_RESPONSE_NONE) {
      return PlatformError("GTK dialog interrupted");
    }
    return response;
  }
};
} // namespace

DialogSelection<std::size_t> NativeChoice(NativeHandle owner, const Choice &choice) {
  if (!GtkAvailable()) {
    return Unsupported("GTK message dialogs");
  }
  Panel panel{ Message(choice.options, choice.kind) };
  for (std::size_t index = 0; index < choice.buttons.size(); ++index) {
    // GtkDialog's convenience button constructor interprets underscores as mnemonics.
    auto *button = gtk_button_new_with_label(choice.buttons[index].label.c_str());
    auto *label = GTK_LABEL(gtk_bin_get_child(GTK_BIN(button)));
    gtk_label_set_line_wrap(label, TRUE);
    gtk_label_set_line_wrap_mode(label, PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(label, static_cast<int>(64 / choice.buttons.size()));
    gtk_widget_set_can_default(button, TRUE);
    gtk_dialog_add_action_widget(panel.dialog, button, static_cast<int>(index + 1));
    gtk_widget_show(button);
    if (index == choice.defaultIndex) {
      gtk_dialog_set_default_response(panel.dialog, static_cast<int>(index + 1));
      gtk_window_set_focus(GTK_WINDOW(panel.dialog), button);
    }
  }
  auto response = panel.Run(owner);
  if (!response) {
    return std::unexpected(response.error());
  }
  if (*response <= 0) {
    return std::nullopt;
  }
  return static_cast<std::size_t>(*response - 1);
}

DialogSelection<std::string> NativeInput(NativeHandle owner, const MessageOptions &options,
                                         std::string_view initial, bool password) {
  if (!GtkAvailable()) {
    return Unsupported("GTK input dialogs");
  }
  Panel panel{ Message(options, MessageKind::Question) };
  auto *entry = GTK_ENTRY(gtk_entry_new());
  // GTK counts code points. Allow an extra one to detect an overlong ASCII paste.
  gtk_entry_set_max_length(entry, MaxInputBytes + 1);
  gtk_entry_set_activates_default(entry, TRUE);
  if (password) {
    gtk_entry_set_visibility(entry, FALSE);
    gtk_entry_set_input_purpose(entry, GTK_INPUT_PURPOSE_PASSWORD);
  } else {
    gtk_entry_set_text(entry, std::string(initial).c_str());
  }
  gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(panel.dialog)), GTK_WIDGET(entry));
  gtk_widget_show(GTK_WIDGET(entry));
  gtk_dialog_add_button(panel.dialog, "_Cancel", GTK_RESPONSE_CANCEL);
  gtk_dialog_add_button(panel.dialog, "_OK", GTK_RESPONSE_OK);
  gtk_dialog_set_default_response(panel.dialog, GTK_RESPONSE_OK);
  gtk_window_set_focus(GTK_WINDOW(panel.dialog), GTK_WIDGET(entry));
  auto response = panel.Run(owner);
  if (!response) {
    return std::unexpected(response.error());
  }
  if (*response != GTK_RESPONSE_OK) {
    return std::nullopt;
  }
  const auto bytes = gtk_entry_buffer_get_bytes(gtk_entry_get_buffer(entry));
  if (bytes > MaxInputBytes) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Dialog input exceeds the byte limit" });
  }
  return std::string(gtk_entry_get_text(entry), bytes);
}

DialogSelection<Color> NativeColor(NativeHandle owner, Color initial) {
  if (!GtkAvailable()) {
    return Unsupported("GTK color chooser");
  }
  Panel panel{ gtk_color_chooser_dialog_new("Choose a color", nullptr) };
  auto *chooser = GTK_COLOR_CHOOSER(panel.dialog);
  GdkRGBA color{ initial.r / 255.0, initial.g / 255.0, initial.b / 255.0, 1.0 };
  gtk_color_chooser_set_use_alpha(chooser, FALSE);
  gtk_color_chooser_set_rgba(chooser, &color);
  auto response = panel.Run(owner);
  if (!response) {
    return std::unexpected(response.error());
  }
  if (*response != GTK_RESPONSE_OK) {
    return std::nullopt;
  }
  gtk_color_chooser_get_rgba(chooser, &color);
  return Color{ ToByte(color.red), ToByte(color.green), ToByte(color.blue), initial.a };
}

std::expected<bool, Error> NativeProgress(NativeHandle owner, const MessageOptions &options,
                                          const ProgressCallback &poll) {
  if (!GtkAvailable()) {
    return Unsupported("GTK progress dialogs");
  }
  Panel panel{ Message(options) };
  panel.bar = GTK_PROGRESS_BAR(gtk_progress_bar_new());
  panel.poll = &poll;
  gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(panel.dialog)), GTK_WIDGET(panel.bar));
  gtk_widget_show(GTK_WIDGET(panel.bar));
  gtk_dialog_add_button(panel.dialog, "_Cancel", GTK_RESPONSE_CANCEL);
  auto response = panel.Run(owner);
  if (!response) {
    return std::unexpected(response.error());
  }
  return *response == GTK_RESPONSE_OK;
}
} // namespace dune::detail
#else
namespace dune::detail {
DialogSelection<std::size_t> NativeChoice(NativeHandle, const Choice &) {
  return Unsupported("GTK message dialogs");
}
DialogSelection<std::string> NativeInput(NativeHandle, const MessageOptions &, std::string_view, bool) {
  return Unsupported("GTK input dialogs");
}
DialogSelection<Color> NativeColor(NativeHandle, Color) {
  return Unsupported("GTK color chooser");
}
std::expected<bool, Error> NativeProgress(NativeHandle, const MessageOptions &, const ProgressCallback &) {
  return Unsupported("GTK progress dialogs");
}
} // namespace dune::detail
#endif

namespace dune::detail {
#ifdef DUNE_WINDOW_GTK_PRINT
DialogSelection<PrintSettings> NativePrint(NativeHandle owner) {
  if (!GtkAvailable()) {
    return Unsupported("GTK print dialog");
  }
  Panel panel{ gtk_print_unix_dialog_new("Print settings", nullptr) };
  auto *dialog = GTK_PRINT_UNIX_DIALOG(panel.dialog);
  gtk_button_set_label(GTK_BUTTON(gtk_dialog_get_widget_for_response(panel.dialog, GTK_RESPONSE_OK)),
                       "_Select");
  gtk_print_unix_dialog_set_manual_capabilities(dialog, GTK_PRINT_CAPABILITY_COPIES);
  gtk_print_unix_dialog_set_embed_page_setup(dialog, TRUE);
  auto response = panel.Run(owner);
  if (!response) {
    return std::unexpected(response.error());
  }
  if (*response != GTK_RESPONSE_OK) {
    return std::nullopt;
  }
  // Only inspect the controls. No GtkPrintJob is created or submitted.
  auto *printer = gtk_print_unix_dialog_get_selected_printer(dialog);
  const char *name = printer ? gtk_printer_get_name(printer) : nullptr;
  if (!name || !*name) {
    return Unsupported("Selected printer");
  }
  g_autoptr(GtkPrintSettings) settings = gtk_print_unix_dialog_get_settings(dialog);
  auto *page = gtk_print_unix_dialog_get_page_setup(dialog);
  if (!settings || !page) {
    return PlatformError("Cannot read GTK print settings");
  }
  const auto copies = gtk_print_settings_get_n_copies(settings);
  if (strnlen(name, 1025) > 1024 || copies < 1 || copies > 9999) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Print settings exceed the dialog limits" });
  }
  const auto orientation = gtk_page_setup_get_orientation(page);
  return PrintSettings{ name, static_cast<std::uint32_t>(copies),
                        orientation == GTK_PAGE_ORIENTATION_LANDSCAPE ||
                            orientation == GTK_PAGE_ORIENTATION_REVERSE_LANDSCAPE };
}
#else
DialogSelection<PrintSettings> NativePrint(NativeHandle) {
  return Unsupported("GTK Unix print dialog");
}
#endif
} // namespace dune::detail
