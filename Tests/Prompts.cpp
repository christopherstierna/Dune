#include "../Source/Window/Prompts.hpp"

#include "Check.hpp"

#include <limits>
#include <stdexcept>
#include <thread>
#include <utility>

namespace {
using namespace dune;
const auto mainThread = std::this_thread::get_id();
const Window *liveOwner{};
const MessageOptions prompt{ "Note", "Continue?" };
const AboutOptions about{ "Résumé", "1.4", "A & B" };
const ButtonDialogOptions buttons{
  prompt, { { 42, "Skip" }, { 0, "Cancel" }, { UINT32_MAX, "Go" } }, UINT32_MAX, 0
};

// Only the desktop boundary is simulated. The production API validates, dispatches and maps results.
struct Desktop {
  unsigned requests{};
  bool unavailable{};
  bool Available() {
    ++requests;
    return !unavailable;
  }
  std::optional<std::size_t> index;
  detail::MessageKind kind{};
  MessageOptions message;
  std::size_t primary{};
  std::optional<std::size_t> cancel;
  std::optional<std::string> input;
  bool masked{};
  std::string initial;
  Color initialColor;
  bool pickColor{};
  std::optional<double> fraction;
  std::optional<PrintSettings> settings;
};
Desktop desktop;
} // namespace

namespace dune {
Window::Window(const WindowConfig &) {}
Window::~Window() = default;
bool Window::IsOpen() const noexcept {
  CHECK(detail::IsWindowThread());
  return this == liveOwner;
}
NativeHandle Window::Handle() const {
  CHECK(IsOpen());
  return X11Handle{};
}

namespace detail {
WindowPeer::~WindowPeer() = default;
bool IsWindowThread() noexcept {
  return std::this_thread::get_id() == mainThread;
}
DialogSelection<std::size_t> NativeChoice(NativeHandle, const Choice &choice) {
  if (!desktop.Available()) {
    return Unsupported("Choice");
  }
  desktop.kind = choice.kind;
  desktop.message = choice.options;
  desktop.primary = choice.defaultIndex;
  desktop.cancel = choice.cancelIndex;
  return desktop.index;
}
DialogSelection<std::string> NativeInput(NativeHandle, const MessageOptions &, std::string_view initial,
                                         bool password) {
  if (!desktop.Available()) {
    return Unsupported("Input");
  }
  desktop.initial = initial;
  desktop.masked = password;
  return desktop.input;
}
DialogSelection<Color> NativeColor(NativeHandle, Color initial) {
  if (!desktop.Available()) {
    return Unsupported("Color");
  }
  desktop.initialColor = initial;
  if (!desktop.pickColor) {
    return std::nullopt;
  }
  return Color{ 1, 2, 3, initial.a };
}
std::expected<bool, Error> NativeProgress(NativeHandle, const MessageOptions &,
                                          const ProgressCallback &poll) {
  if (!desktop.Available()) {
    return Unsupported("Progress");
  }
  const auto state = PollProgress(poll);
  if (!state) {
    return std::unexpected(state.error());
  }
  desktop.fraction = state->fraction;
  return state->finished; // Simulate cancellation after the first unfinished update.
}
DialogSelection<PrintSettings> NativePrint(NativeHandle) {
  if (!desktop.Available()) {
    return Unsupported("Print");
  }
  return desktop.settings;
}
} // namespace detail
} // namespace dune

namespace {
bool Failed(const auto &result, ErrorCode code = ErrorCode::InvalidArgument) {
  return !result && result.error().Code() == code;
}

void CheckRejected(const Window &owner, ErrorCode code) {
  const auto before = desktop.requests;
  CHECK(Failed(InformationDialog(owner, prompt), code));
  CHECK(Failed(WarningDialog(owner, prompt), code));
  CHECK(Failed(ErrorDialog(owner, prompt), code));
  CHECK(Failed(YesNoDialog(owner, prompt), code));
  CHECK(Failed(SaveDiscardCancelDialog(owner, prompt), code));
  CHECK(Failed(CustomButtonDialog(owner, buttons), code));
  CHECK(Failed(AboutDialog(owner, about), code));
  CHECK(Failed(ColorDialog(owner, {}), code));
  CHECK(Failed(TextInputDialog(owner, prompt), code));
  CHECK(Failed(PasswordInputDialog(owner, prompt), code));
  CHECK(Failed(PrintDialog(owner), code));
  CHECK(Failed(ProgressDialog(owner, prompt, [] { return ProgressState{}; }), code));
  if (code == ErrorCode::InvalidState) {
    CHECK(Failed(AboutDialog(owner, {}), code));
    CHECK(Failed(CustomButtonDialog(owner, {}), code));
    CHECK(desktop.requests == before);
  }
}

void CheckInvalid(const Window &owner) {
  const auto before = desktop.requests;
  const std::string nul{ "a\0b", 3 };
  CHECK(Failed(InformationDialog(owner, { "No body", "" })));
  CHECK(Failed(WarningDialog(owner, { nul, "body" })));
  CHECK(Failed(ErrorDialog(owner, { "title", "\xff" })));
  CHECK(Failed(YesNoDialog(owner, { std::string(1025, 't'), "body" })));
  CHECK(Failed(SaveDiscardCancelDialog(owner, { "", std::string(8193, 'm') })));
  CHECK(Failed(AboutDialog(owner, { "", "1", "" })));
  CHECK(Failed(AboutDialog(owner, { "A", std::string(129, 'v'), "" })));
  CHECK(Failed(AboutDialog(owner, { "A", "1", std::string(8001, 'c') })));
  CHECK(Failed(PasswordInputDialog(owner, { "", nul })));
  CHECK(Failed(ProgressDialog(owner, prompt, {})));
  CHECK(Failed(TextInputDialog(owner, prompt, std::string(4097, 'a'))));
  for (const std::string &bad : { nul, std::string{ "\r" }, std::string{ "\n" }, std::string{ "\x80" } }) {
    CHECK(Failed(TextInputDialog(owner, prompt, bad)));
    CHECK(Failed(CustomButtonDialog(owner, { prompt, { { 1, bad } }, 1, {} })));
  }
  CHECK(Failed(CustomButtonDialog(owner, { prompt, {}, 1, {} })));
  CHECK(Failed(CustomButtonDialog(owner, { prompt, { { 1, "" } }, 1, {} })));
  CHECK(Failed(CustomButtonDialog(owner, { prompt, { { 1, std::string(65, 'a') } }, 1, {} })));
  CHECK(Failed(CustomButtonDialog(owner, { prompt, { { 1, "X" }, { 1, "Y" } }, 1, {} })));
  CHECK(Failed(CustomButtonDialog(owner, { prompt, buttons.buttons, 4, {} })));
  CHECK(Failed(CustomButtonDialog(owner, { prompt, buttons.buttons, 0, 4 })));
  CHECK(desktop.requests == before);
}

void CheckChoices(const Window &owner) {
  using detail::MessageKind;
  desktop.index = 0;
  CHECK(InformationDialog(owner, { std::string(1024, 't'), std::string(8192, 'm') }) == true);
  CHECK(desktop.kind == MessageKind::Information);
  CHECK(WarningDialog(owner, prompt) == true && desktop.kind == MessageKind::Warning);
  CHECK(ErrorDialog(owner, prompt) == true && desktop.kind == MessageKind::Error);
  CHECK(AboutDialog(owner, about) == true && desktop.message.title == about.name);
  CHECK(desktop.message.message.contains(about.version) && desktop.message.message.contains(about.credits));
  CHECK(YesNoDialog(owner, prompt) == true);
  CHECK(desktop.kind == MessageKind::Question && desktop.primary == 1 && !desktop.cancel);
  CHECK(SaveDiscardCancelDialog(owner, prompt) == SaveDecision::Save);
  CHECK(desktop.primary == 0 && desktop.cancel == 2);
  CHECK(CustomButtonDialog(owner, buttons) == 42u && desktop.primary == 2 && desktop.cancel == 1);
  auto reordered = buttons;
  std::swap(reordered.buttons.front(), reordered.buttons.back());
  CHECK(CustomButtonDialog(owner, reordered) == UINT32_MAX && desktop.primary == 0);
  desktop.index = 1;
  CHECK(YesNoDialog(owner, prompt) == false);
  CHECK(SaveDiscardCancelDialog(owner, prompt) == SaveDecision::Discard);
  desktop.index = 2;
  CHECK(SaveDiscardCancelDialog(owner, prompt) == std::nullopt);
  CHECK(CustomButtonDialog(owner, buttons) == UINT32_MAX);
  desktop.index.reset();
  CHECK(InformationDialog(owner, prompt) == std::nullopt);
  CHECK(YesNoDialog(owner, prompt) == std::nullopt);
  CHECK(SaveDiscardCancelDialog(owner, prompt) == std::nullopt);
  CHECK(CustomButtonDialog(owner, buttons) == 0u);
  ButtonDialogOptions actions{ prompt, {}, 0, {} };
  for (unsigned i = 0; i < 8; ++i) {
    actions.buttons.push_back({ i, std::string(64, 'x') });
  }
  CHECK(CustomButtonDialog(owner, actions) == std::nullopt);
  actions.buttons.push_back({ 8, "Extra" });
  CHECK(Failed(CustomButtonDialog(owner, actions)));
  desktop.index = 3;
  CHECK(Failed(YesNoDialog(owner, prompt), ErrorCode::Platform));
  CHECK(Failed(SaveDiscardCancelDialog(owner, prompt), ErrorCode::Platform));
  CHECK(Failed(CustomButtonDialog(owner, buttons), ErrorCode::Platform));
}

void CheckInput(const Window &owner) {
  const Color initial{ 5, 6, 7, 23 };
  CHECK(ColorDialog(owner, initial) == std::nullopt && desktop.initialColor == initial);
  desktop.pickColor = true;
  CHECK(ColorDialog(owner, initial) == Color{ 1, 2, 3, 23 });
  CHECK(TextInputDialog(owner, prompt, "東京") == std::nullopt);
  CHECK(!desktop.masked && desktop.initial == "東京");
  desktop.input = "";
  CHECK(TextInputDialog(owner, prompt) == "");
  desktop.input = "雪🌊";
  CHECK(TextInputDialog(owner, prompt, std::string(4096, 'x')) == *desktop.input);
  desktop.input = std::string(4096, 'x');
  CHECK(TextInputDialog(owner, prompt) == *desktop.input);
  desktop.input = "\xff";
  CHECK(Failed(TextInputDialog(owner, prompt), ErrorCode::Platform));
  desktop.input.reset();
  CHECK(PasswordInputDialog(owner, prompt) == std::nullopt && desktop.masked && desktop.initial.empty());
  const std::string sample = "dummy-value";
  desktop.input = sample;
  CHECK(PasswordInputDialog(owner, prompt) == sample);
  desktop.input = sample + "\n";
  const auto malformed = PasswordInputDialog(owner, prompt);
  CHECK(Failed(malformed, ErrorCode::Platform) && !malformed.error().Message().contains(sample));
  desktop.input = sample + std::string(4096, 'x');
  const auto excess = PasswordInputDialog(owner, prompt);
  CHECK(Failed(excess, ErrorCode::LimitExceeded) && !excess.error().Message().contains(sample));
}

void CheckProgressAndPrint(const Window &owner) {
  CHECK(ProgressDialog(owner, prompt, [] { return ProgressState{}; }) == false && !desktop.fraction);
  CHECK(ProgressDialog(owner, prompt, [] { return ProgressState{ 1., false }; }) == false);
  CHECK(desktop.fraction == 1.);
  for (double bad :
       { -0.1, 1.1, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity() }) {
    CHECK(Failed(ProgressDialog(owner, prompt, [=] { return ProgressState{ bad, false }; })));
  }
  CHECK(Failed(ProgressDialog(owner, prompt, []() -> ProgressState { throw std::runtime_error("test"); }),
               ErrorCode::InvalidState));
  CHECK(ProgressDialog(owner, prompt, [&] {
          CheckRejected(owner, ErrorCode::InvalidState);
          return ProgressState{ 0., true };
        }) == true);
  CHECK(PrintDialog(owner) == std::nullopt);
  desktop.settings = PrintSettings{ "Printer 東京", 9999, true };
  const auto print = PrintDialog(owner);
  CHECK(print && *print && (**print).copies == 9999 && (**print).landscape);
  for (const auto &name : { std::string{}, std::string{ "\xff" }, std::string(1025, 'p') }) {
    desktop.settings = PrintSettings{ name };
    CHECK(Failed(PrintDialog(owner), ErrorCode::Platform));
  }
  for (unsigned copies : { 0, 10000 }) {
    desktop.settings = PrintSettings{ "Printer", copies };
    CHECK(Failed(PrintDialog(owner), ErrorCode::Platform));
  }
  CHECK((**print).printer == "Printer 東京");
}
} // namespace

int main() {
  const Window owner{ WindowConfig{} };
  liveOwner = &owner;
  CheckRejected(Window{ WindowConfig{} }, ErrorCode::InvalidState);
  std::thread([&] { CheckRejected(owner, ErrorCode::InvalidState); }).join();
  CheckInvalid(owner);
  desktop.unavailable = true;
  CheckRejected(owner, ErrorCode::Unsupported);
  desktop.unavailable = false;
  CheckChoices(owner);
  CheckInput(owner);
  CheckProgressAndPrint(owner);
}
