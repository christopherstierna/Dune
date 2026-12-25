#include "Prompts.hpp"

#include "Dialogs.hpp"

#include <algorithm>
#include <array>

namespace dune {
namespace {
using detail::Choice;
using detail::DialogScope;
using detail::MessageKind;

auto InvalidOptions() {
  return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid dialog options" });
}

bool Valid(std::string_view text, std::size_t limit) {
  return text.size() <= limit && detail::ValidText(text);
}

bool ValidMessage(const MessageOptions &options) {
  return Valid(options.title, 1024) && !options.message.empty() && Valid(options.message, 8192);
}

bool SingleLine(std::string_view text, std::size_t limit) {
  return Valid(text, limit) && text.find_first_of("\r\n") == std::string_view::npos;
}

DialogSelection<std::size_t> Choose(NativeHandle owner, const Choice &choice) {
  if (!ValidMessage(choice.options)) {
    return InvalidOptions();
  }
  auto selected = detail::NativeChoice(owner, choice);
  if (selected && *selected && **selected >= choice.buttons.size()) {
    return detail::PlatformError("Unexpected dialog action");
  }
  return selected;
}

DialogSelection<bool> Answer(NativeHandle owner, const Choice &choice) {
  const auto selected = Choose(owner, choice);
  if (!selected) {
    return std::unexpected(selected.error());
  }
  if (!*selected) {
    return std::nullopt;
  }
  return **selected == 0;
}

DialogSelection<bool> Notify(const Window &owner, const MessageOptions &options, MessageKind kind) {
  DialogScope scope{ owner };
  if (!scope.active) {
    return detail::DialogStateError();
  }
  const DialogButton ok{ 0, "OK" };
  return Answer(owner.Handle(), { kind, options, { &ok, 1 }, 0, {} });
}

DialogSelection<std::string> Input(const Window &owner, const MessageOptions &options,
                                   std::string_view initial, bool password) {
  DialogScope scope{ owner };
  if (!scope.active) {
    return detail::DialogStateError();
  }
  if (!ValidMessage(options) || !SingleLine(initial, detail::MaxInputBytes)) {
    return InvalidOptions();
  }
  auto value = detail::NativeInput(owner.Handle(), options, initial, password);
  if (value && *value) {
    if ((**value).size() > detail::MaxInputBytes) {
      return std::unexpected(Error{ ErrorCode::LimitExceeded, "Dialog input exceeds 4096 UTF-8 bytes" });
    }
    if (!SingleLine(**value, detail::MaxInputBytes)) {
      return detail::PlatformError("Invalid dialog input");
    }
  }
  return value;
}
} // namespace

DialogSelection<bool> InformationDialog(const Window &owner, const MessageOptions &options) {
  return Notify(owner, options, MessageKind::Information);
}

DialogSelection<bool> WarningDialog(const Window &owner, const MessageOptions &options) {
  return Notify(owner, options, MessageKind::Warning);
}

DialogSelection<bool> ErrorDialog(const Window &owner, const MessageOptions &options) {
  return Notify(owner, options, MessageKind::Error);
}

DialogSelection<bool> YesNoDialog(const Window &owner, const MessageOptions &options) {
  DialogScope scope{ owner };
  if (!scope.active) {
    return detail::DialogStateError();
  }
  const std::array buttons{ DialogButton{ 0, "Yes" }, DialogButton{ 1, "No" } };
  return Answer(owner.Handle(), { MessageKind::Question, options, buttons, 1, {} });
}

DialogSelection<SaveDecision> SaveDiscardCancelDialog(const Window &owner, const MessageOptions &options) {
  DialogScope scope{ owner };
  if (!scope.active) {
    return detail::DialogStateError();
  }
  const std::array buttons{ DialogButton{ 0, "Save" }, DialogButton{ 1, "Discard" },
                            DialogButton{ 2, "Cancel" } };
  const auto selected = Choose(owner.Handle(), { MessageKind::Question, options, buttons, 0, 2 });
  if (!selected) {
    return std::unexpected(selected.error());
  }
  if (!*selected || **selected == 2) {
    return std::nullopt;
  }
  return **selected == 0 ? SaveDecision::Save : SaveDecision::Discard;
}

DialogSelection<std::uint32_t> CustomButtonDialog(const Window &owner, const ButtonDialogOptions &options) {
  DialogScope scope{ owner };
  if (!scope.active) {
    return detail::DialogStateError();
  }
  const auto &buttons = options.buttons;
  if (buttons.empty() || buttons.size() > 8) {
    return InvalidOptions();
  }
  std::optional<std::size_t> primary, cancel;
  for (std::size_t i = 0; i < buttons.size(); ++i) {
    const auto &[id, label] = buttons[i];
    if (label.empty() || !SingleLine(label, 64) || std::ranges::count(buttons, id, &DialogButton::id) != 1) {
      return InvalidOptions();
    }
    if (id == options.defaultId) {
      primary = i;
    }
    if (id == options.cancelId) {
      cancel = i;
    }
  }
  if (!primary || (options.cancelId && !cancel)) {
    return InvalidOptions();
  }
  auto selected =
      Choose(owner.Handle(), { MessageKind::Question, options.prompt, buttons, *primary, cancel });
  if (!selected) {
    return std::unexpected(selected.error());
  }
  return *selected ? buttons[**selected].id : options.cancelId;
}

DialogSelection<Color> ColorDialog(const Window &owner, Color initial) {
  DialogScope scope{ owner };
  if (!scope.active) {
    return detail::DialogStateError();
  }
  return detail::NativeColor(owner.Handle(), initial);
}

DialogSelection<std::string> TextInputDialog(const Window &owner, const MessageOptions &options,
                                             std::string_view initial) {
  return Input(owner, options, initial, false);
}

DialogSelection<std::string> PasswordInputDialog(const Window &owner, const MessageOptions &options) {
  return Input(owner, options, {}, true);
}

std::expected<ProgressState, Error> detail::PollProgress(const ProgressCallback &poll) {
  try {
    auto state = poll();
    if (state.fraction && !(*state.fraction >= 0 && *state.fraction <= 1)) {
      return std::unexpected(Error{ ErrorCode::InvalidArgument, "Progress must be in [0,1]" });
    }
    return state;
  } catch (...) {
    return std::unexpected(Error{ ErrorCode::InvalidState, "Progress callback failed" });
  }
}

std::expected<bool, Error> ProgressDialog(const Window &owner, const MessageOptions &options,
                                          const ProgressCallback &poll) {
  DialogScope scope{ owner };
  if (!scope.active) {
    return detail::DialogStateError();
  }
  if (!ValidMessage(options) || !poll) {
    return InvalidOptions();
  }
  return detail::NativeProgress(owner.Handle(), options, poll);
}

DialogSelection<bool> AboutDialog(const Window &owner, const AboutOptions &options) {
  DialogScope scope{ owner };
  if (!scope.active) {
    return detail::DialogStateError();
  }
  if (options.name.empty() || !Valid(options.name, 256) || options.version.empty() ||
      !Valid(options.version, 128) || !Valid(options.credits, 8000)) {
    return InvalidOptions();
  }
  MessageOptions prompt{ options.name, options.version };
  if (!options.credits.empty()) {
    prompt.message += "\n\n" + options.credits;
  }
  const DialogButton ok{ 0, "OK" };
  return Answer(owner.Handle(), { MessageKind::Information, prompt, { &ok, 1 }, 0, {} });
}

DialogSelection<PrintSettings> PrintDialog(const Window &owner) {
  DialogScope scope{ owner };
  if (!scope.active) {
    return detail::DialogStateError();
  }
  auto result = detail::NativePrint(owner.Handle());
  if (result && *result) {
    const auto &settings = **result;
    if (settings.printer.empty() || !Valid(settings.printer, 1024) || !settings.copies ||
        settings.copies > 9999) {
      return detail::PlatformError("Invalid printer selection");
    }
  }
  return result;
}
} // namespace dune
