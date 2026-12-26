#include "Check.hpp"

#include <array>
#include <gtk/gtk.h>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include <Dune/Window.hpp>

namespace {
// Inspect only this process's GTK windows. Never synthesize desktop input.
GtkDialog *Prompt() {
  GtkDialog *dialog{};
  auto *windows = gtk_window_list_toplevels();
  for (auto *item = windows; item; item = item->next) {
    if (GTK_IS_DIALOG(item->data) && gtk_widget_get_visible(GTK_WIDGET(item->data)) &&
        gtk_window_get_modal(GTK_WINDOW(item->data))) {
      dialog = GTK_DIALOG(item->data);
      break;
    }
  }
  g_list_free(windows);
  return dialog;
}

void OnPrompt(void (*action)(GtkDialog *)) {
  static void (*next)(GtkDialog *){};
  CHECK(!next);
  next = action;
  g_timeout_add(
      20,
      [](gpointer) -> gboolean {
        if (auto *dialog = Prompt()) {
          std::exchange(next, nullptr)(dialog);
          return G_SOURCE_REMOVE;
        }
        return G_SOURCE_CONTINUE;
      },
      nullptr);
}

void Accept(GtkDialog *dialog) {
  CHECK(gtk_window_activate_default(GTK_WINDOW(dialog)));
}

void Dismiss(GtkDialog *dialog) {
  // The dialog's Escape binding emits this action signal.
  g_signal_emit_by_name(dialog, "close");
}

GtkWidget *Control(GtkDialog *dialog, GType type) {
  CHECK(dialog);
  auto *children = gtk_container_get_children(GTK_CONTAINER(gtk_dialog_get_content_area(dialog)));
  GtkWidget *control{};
  for (auto *item = children; item; item = item->next) {
    if (g_type_is_a(G_OBJECT_TYPE(item->data), type)) {
      control = GTK_WIDGET(item->data);
      break;
    }
  }
  g_list_free(children);
  CHECK(control && gtk_widget_get_visible(control));
  return control;
}

void Decisions(const dune::Window &owner) {
  using namespace dune;
  const MessageOptions prompt{ "Note", "Save changes?" };
  OnPrompt(Dismiss);
  CHECK(SaveDiscardCancelDialog(owner, prompt) == std::nullopt);
  OnPrompt(Accept);
  CHECK(SaveDiscardCancelDialog(owner, prompt) == SaveDecision::Save);
  OnPrompt([](GtkDialog *dialog) {
    auto *button = gtk_dialog_get_widget_for_response(dialog, 2);
    CHECK(GTK_IS_BUTTON(button) && std::string_view(gtk_button_get_label(GTK_BUTTON(button))) == "Discard");
    gtk_button_clicked(GTK_BUTTON(button));
  });
  CHECK(SaveDiscardCancelDialog(owner, prompt) == SaveDecision::Discard);
  OnPrompt(Dismiss);
  CHECK(YesNoDialog(owner, prompt) == std::nullopt);
  OnPrompt(Accept);
  CHECK(YesNoDialog(owner, prompt) == false);

  const ButtonDialogOptions custom{ prompt, { { 91, "A_B" }, { 0, "Default" }, { 45, "Back" } }, 0, 45 };
  OnPrompt(Accept);
  CHECK(CustomButtonDialog(owner, custom) == 0u);
  OnPrompt(Dismiss);
  CHECK(CustomButtonDialog(owner, custom) == 45u);
  OnPrompt([](GtkDialog *dialog) {
    auto *button = gtk_dialog_get_widget_for_response(dialog, 1);
    CHECK(GTK_IS_BUTTON(button) && std::string_view(gtk_button_get_label(GTK_BUTTON(button))) == "A_B");
    gtk_button_clicked(GTK_BUTTON(button));
  });
  CHECK(CustomButtonDialog(owner, custom) == 91u);
  OnPrompt(Accept);
  CHECK(InformationDialog(owner, prompt) == true);
  OnPrompt(Accept);
  CHECK(WarningDialog(owner, prompt) == true);
  OnPrompt(Accept);
  CHECK(ErrorDialog(owner, prompt) == true);
  OnPrompt(Accept);
  CHECK(AboutDialog(owner, { "Note", "1.4", "Dune 東京" }) == true);
}

void Input(const dune::Window &owner) {
  using namespace dune;
  const MessageOptions prompt{ "Input", "Test the field" };
  OnPrompt([](GtkDialog *dialog) {
    auto *entry = GTK_ENTRY(Control(dialog, GTK_TYPE_ENTRY));
    CHECK(gtk_entry_get_visibility(entry) && std::string_view(gtk_entry_get_text(entry)) == "東京");
    gtk_entry_set_text(entry, "Café 🌊");
    g_signal_emit_by_name(entry, "activate");
  });
  CHECK(TextInputDialog(owner, prompt, "東京") == "Café 🌊");
  OnPrompt(Accept);
  CHECK(TextInputDialog(owner, prompt) == "");
  OnPrompt(Dismiss);
  CHECK(TextInputDialog(owner, prompt) == std::nullopt);
  OnPrompt([](GtkDialog *dialog) {
    auto *entry = GTK_ENTRY(Control(dialog, GTK_TYPE_ENTRY));
    gtk_entry_set_text(entry, std::string(4097, 'a').c_str());
    Accept(dialog);
  });
  const auto oversized = TextInputDialog(owner, prompt);
  CHECK(!oversized && oversized.error().Code() == ErrorCode::LimitExceeded);
  OnPrompt([](GtkDialog *dialog) {
    auto *entry = GTK_ENTRY(Control(dialog, GTK_TYPE_ENTRY));
    CHECK(!gtk_entry_get_visibility(entry) && gtk_entry_get_text_length(entry) == 0);
    gtk_entry_set_text(entry, "sample");
    Accept(dialog);
  });
  const auto secret = PasswordInputDialog(owner, prompt);
  CHECK(secret && *secret && (**secret).size() == 6);
  OnPrompt(Dismiss);
  CHECK(PasswordInputDialog(owner, prompt) == std::nullopt);

  const Color initial{ 13, 191, 225, 88 };
  OnPrompt([](GtkDialog *dialog) { gtk_dialog_response(dialog, GTK_RESPONSE_OK); });
  CHECK(ColorDialog(owner, initial) == initial);
  OnPrompt([](GtkDialog *dialog) {
    CHECK(GTK_IS_COLOR_CHOOSER(dialog));
    auto *chooser = GTK_COLOR_CHOOSER(dialog);
    CHECK(!gtk_color_chooser_get_use_alpha(chooser));
    const GdkRGBA red{ 1, 0, 0, 1 };
    gtk_color_chooser_set_rgba(chooser, &red);
    gtk_dialog_response(dialog, GTK_RESPONSE_OK);
  });
  CHECK(ColorDialog(owner, initial) == Color{ 255, 0, 0, 88 });
  OnPrompt([](GtkDialog *dialog) { gtk_dialog_response(dialog, GTK_RESPONSE_CANCEL); });
  CHECK(ColorDialog(owner, initial) == std::nullopt);
}

void ContextMenu(dune::Window &owner) {
  using namespace dune;
  if (!owner.Capabilities().contextMenu) {
    return;
  }
  const std::array commands{ Command{ 7, "Open" } };
  CHECK(owner.SetCommands(commands));
  for (bool select : { false, true }) {
    const auto timer = g_timeout_add(
        50,
        [](gpointer data) -> gboolean {
          auto *menu = gtk_grab_get_current();
          if (!GTK_IS_MENU(menu)) {
            return G_SOURCE_CONTINUE;
          }
          if (*static_cast<bool *>(data)) {
            auto *items = gtk_container_get_children(GTK_CONTAINER(menu));
            CHECK(items && GTK_IS_MENU_ITEM(items->data));
            gtk_menu_shell_activate_item(GTK_MENU_SHELL(menu), GTK_WIDGET(items->data), TRUE);
            g_list_free(items);
          } else {
            gtk_menu_popdown(GTK_MENU(menu));
          }
          return G_SOURCE_CONTINUE;
        },
        &select);
    auto result = owner.ShowContextMenu({ { 7 } }, { 80, 50 });
    g_source_remove(timer);
    CHECK(result);
    int received{};
    while (auto event = PollEvent()) {
      if (auto *command = event.GetIf<EventCommand>()) {
        CHECK(command->id == 7 && event.Window() == owner.Id());
        ++received;
      }
    }
    CHECK(received == (select ? 1 : 0));
  }
}

void Progress(const dune::Window &owner) {
  using namespace dune;
  const MessageOptions prompt{ "Testing", "Progress" };
  OnPrompt(Dismiss);
  CHECK(ProgressDialog(owner, prompt, [] { return ProgressState{}; }) == false);
  int ticks = 0;
  const auto done = ProgressDialog(owner, prompt, [&] {
    auto *bar = GTK_PROGRESS_BAR(Control(Prompt(), GTK_TYPE_PROGRESS_BAR));
    ++ticks;
    if (ticks == 1) {
      return ProgressState{};
    }
    if (ticks == 2) {
      return ProgressState{ 0.5, false };
    }
    CHECK(gtk_progress_bar_get_fraction(bar) == 0.5);
    return ProgressState{ 1., true };
  });
  CHECK(done == true && ticks == 3);
}
} // namespace

int main() try {
  using namespace dune;
  // Keep the color chooser's history out of the user's desktop settings.
  CHECK(g_setenv("GSETTINGS_BACKEND", "memory", TRUE));
  Window owner{ "Dialog owner", 400, 200 };
  if (!gtk_init_check(nullptr, nullptr)) {
    return 77;
  }
  const auto id = owner.Id();
  ContextMenu(owner);
  Decisions(owner);
  Input(owner);
  Progress(owner);
#ifdef DUNE_WINDOW_GTK_PRINT
  OnPrompt([](GtkDialog *dialog) { gtk_dialog_response(dialog, GTK_RESPONSE_CANCEL); });
  CHECK(PrintDialog(owner) == std::nullopt);
#else
  const auto print = PrintDialog(owner);
  CHECK(!print && print.error().Code() == ErrorCode::Unsupported);
#endif
  CHECK(!Prompt() && owner.IsOpen() && owner.Id() == id && owner.SetTitle("Owner still active"));
  owner.RequestRedraw();
  while (const auto event = PollEvent()) {
    if (event.Window() == id && event.IsType<EventWindowRedraw>()) {
      return 0;
    }
  }
  return 1;
} catch (const std::runtime_error &error) {
  const std::string_view reason = error.what();
  std::cerr << reason << '\n';
  const bool unavailable =
      reason.starts_with("XOpenDisplay failed") || reason.starts_with("wl_display_connect failed");
  return unavailable ? 77 : 1;
}
