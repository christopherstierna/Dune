#include "Check.hpp"

#include <array>
#include <string_view>

#include <Dune/Window.hpp>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>

namespace {
enum class Action : UINT_PTR { Default = 700, Escape, Edit, Mask };

// A thread-local modal loop dispatches this owner's timer. Address only the
// focused control of our own dialog, without injecting system keyboard input.
void CALLBACK Respond(HWND owner, UINT, UINT_PTR timer, DWORD) {
  const HWND dialog = GetActiveWindow();
  if (!dialog || dialog == owner) {
    return;
  }
  CHECK(GetWindowThreadProcessId(dialog, nullptr) == GetCurrentThreadId());
  CHECK(GetWindow(dialog, GW_OWNER) == owner && !IsWindowEnabled(owner));
  wchar_t title[32]{};
  CHECK(GetWindowTextW(dialog, title, 32) && std::wstring_view{ title } == L"Dune dialog test");
  const HWND focus = GetFocus();
  CHECK(focus && IsChild(dialog, focus));
  CHECK(KillTimer(owner, timer));
  const auto action = static_cast<Action>(timer);
  if (action == Action::Edit || action == Action::Mask) {
    const auto style = GetWindowLongPtrW(focus, GWL_STYLE);
    CHECK(!(style & ES_READONLY) && ((style & ES_PASSWORD) != 0) == (action == Action::Mask));
    CHECK(SetWindowTextW(focus, action == Action::Edit ? L"東京🌊" : L"dummy"));
  }
  const auto key = action == Action::Escape || action == Action::Mask ? VK_ESCAPE : VK_RETURN;
  CHECK(PostMessageW(focus, WM_KEYDOWN, key, 1));
}

void CheckCommands() {
  using namespace dune;
  Window owner{ "Commands", 400, 200 };
  auto handle = std::get<Win32Handle>(owner.Handle()).window;
  constexpr CommandId action = (CommandId{ 1 } << 40) + 1;
  const std::array commands{ Command{ action, "Save & close", Shortcut{ Key::S } } };
  RECT before{}, after{};
  CHECK(GetClientRect(handle, &before));
  CHECK(owner.SetCommands(commands) && owner.SetMenuBar({ { 0, "File", { { action } } } }));
  CHECK(GetClientRect(handle, &after) && EqualRect(&before, &after));
  auto popup = GetSubMenu(GetMenu(handle), 0);
  CHECK(popup && GetMenuItemCount(popup) == 1);
  const auto item = GetMenuItemID(popup, 0);
  SendMessageW(handle, WM_COMMAND, item, 0);
  CHECK(PostMessageW(handle, WM_KEYDOWN, 'S', 0x001f0001));
  CHECK(PostMessageW(handle, WM_KEYDOWN, 'S', 0x401f0001));
  CHECK(PostMessageW(handle, WM_KEYUP, 'S', static_cast<LPARAM>(0xc01f0001u)));
  int delivered{};
  while (auto event = PollEvent()) {
    if (auto *command = event.GetIf<EventCommand>()) {
      CHECK(command->id == action && event.Window() == owner.Id());
      ++delivered;
    }
    CHECK(!event.IsType<EventText>());
  }
  CHECK(delivered == 2 && !owner.Input().Pressed(Key::S));
  CHECK(owner.SetMenuBar({}) && !GetMenu(handle));
  CHECK(GetClientRect(handle, &after) && EqualRect(&before, &after));
}

void CheckPrompts() {
  using namespace dune;
  Window owner{ "Dialog owner", 400, 200 };
  const auto handle = std::get<Win32Handle>(owner.Handle()).window;
  const auto respond = [handle](Action action) {
    CHECK(IsWindowEnabled(handle) && GetFocus() == handle);
    CHECK(SetTimer(handle, static_cast<UINT_PTR>(action), 50, Respond));
  };
  const MessageOptions prompt{ "Dune dialog test", "Test the focused control." };
  respond(Action::Default);
  const auto answer = YesNoDialog(owner, prompt);
  CHECK(answer && *answer && !**answer);
  respond(Action::Escape);
  const auto save = SaveDiscardCancelDialog(owner, prompt);
  CHECK(save && !*save);

  const ButtonDialogOptions buttons{ prompt, { { 44, "One" }, { 71, "Two" }, { 3, "Back" } }, 71, 3 };
  respond(Action::Default);
  const auto selected = CustomButtonDialog(owner, buttons);
  CHECK(selected && *selected == 71);
  respond(Action::Escape);
  const auto cancelled = CustomButtonDialog(owner, buttons);
  CHECK(cancelled && *cancelled == 3);

  respond(Action::Edit);
  const auto text = TextInputDialog(owner, prompt, "Replace me");
  CHECK(text && *text == "東京🌊");
  respond(Action::Mask);
  const auto password = PasswordInputDialog(owner, prompt);
  CHECK(password && !*password);

  int calls = 0;
  const auto done = ProgressDialog(owner, prompt, [&] {
    ++calls;
    return calls == 1 ? ProgressState{} : ProgressState{ 0.5, calls == 3 };
  });
  CHECK(done && *done && calls == 3);
  respond(Action::Escape);
  const auto stopped = ProgressDialog(owner, prompt, [] { return ProgressState{}; });
  CHECK(stopped && !*stopped);
  CHECK(IsWindowEnabled(handle) && GetFocus() == handle);
  SendMessageW(handle, WM_CHAR, 'Z', 1);
  bool received = false;
  while (auto event = PollEvent()) {
    if (const auto *commit = event.GetIf<EventText>(); commit && event.Window() == owner.Id()) {
      CHECK(commit->text == "Z");
      received = true;
    }
  }
  CHECK(received);
}
} // namespace

int main() {
  CheckCommands();
  using namespace dune;
  Window first{ WindowConfig{ .title = "Win32 text test", .visible = false } };
  Window second{ WindowConfig{ .title = "Second text test", .visible = false, .opacity = .5f } };
  CHECK(first.Capabilities().composition && second.Capabilities().composition);
  CHECK(first.Capabilities().touch && first.Capabilities().pen);
  const auto handle = std::get<Win32Handle>(first.Handle()).window;
  const auto other = std::get<Win32Handle>(second.Handle()).window;
  POINT point{ 40, 40 };
  CHECK(ClientToScreen(handle, &point));
  const auto location = MAKELPARAM(point.x, point.y);
  CHECK(first.SetHitTest([](Point2f) { return HitTest::Drag; }));
  CHECK(SendMessageW(handle, WM_NCHITTEST, 0, location) == HTCAPTION);
  CHECK(first.SetHitTest([](Point2f) { return HitTest::ResizeBottomRight; }));
  CHECK(SendMessageW(handle, WM_NCHITTEST, 0, location) == HTBOTTOMRIGHT);
  CHECK(first.SetHitTest({}) && SendMessageW(handle, WM_NCHITTEST, 0, location) == HTCLIENT);
  CHECK(!first.Capabilities().opacity && second.Capabilities().opacity);
  CHECK(first.Capabilities().exclusiveFullscreen);
  // A hidden HWND cannot acquire a mode, even with valid dimensions.
  const auto exclusive = first.SetExclusiveFullscreen(DisplayMode{ { 800, 600 }, 0 });
  CHECK(!exclusive && exclusive.error().Code() == ErrorCode::InvalidState);
  CHECK(!first.IsExclusiveFullscreen() && first.SetExclusiveFullscreen(std::nullopt));
  // Desktop fullscreen changes styles only. Restoring a hidden window must
  // not show or focus it as a side effect of SetWindowPlacement.
  CHECK(first.SetFullscreen(true));
  CHECK(!IsWindowVisible(handle));
  CHECK(first.SetFullscreen(false));
  CHECK(!IsWindowVisible(handle));
  CHECK(GetClassLongPtrW(handle, GCL_STYLE) & CS_OWNDC);
  CHECK(!(GetClassLongPtrW(other, GCL_STYLE) & CS_OWNDC));
  CHECK(GetWindowLongPtrW(other, GWL_EXSTYLE) & WS_EX_LAYERED);
  BYTE alpha{};
  DWORD flags{};
  CHECK(GetLayeredWindowAttributes(other, nullptr, &alpha, &flags));
  CHECK(alpha == 128 && (flags & LWA_ALPHA));
  CHECK(second.SetOpacity(0.f));
  CHECK(GetLayeredWindowAttributes(other, nullptr, &alpha, &flags) && alpha == 0);
  CHECK(second.SetOpacity(1.f));
  CHECK(GetLayeredWindowAttributes(other, nullptr, &alpha, &flags) && alpha == 255);
  // Win32 sends application activation to every top-level window.
  for (const auto active : { TRUE, FALSE }) {
    SendMessageW(handle, WM_ACTIVATEAPP, active, 0);
    SendMessageW(other, WM_ACTIVATEAPP, active, 0);
  }
  // Capture changes can arrive without a matching contact. Do not synthesize
  // touch or pen events from these notifications, or inject device input.
  SendMessageW(handle, WM_POINTERCAPTURECHANGED, 1, reinterpret_cast<LPARAM>(other));
  SendMessageW(other, WM_POINTERLEAVE, 1, 0);
  SendMessageW(handle, WM_CANCELMODE, 0, 0);
  // Use only our hidden HWNDs. Real pre-edit and candidate UI need a live IME.
  SendMessageW(handle, WM_IME_STARTCOMPOSITION, 0, 0);
  SendMessageW(handle, WM_IME_COMPOSITION, 0, 0);
  SendMessageW(handle, WM_IME_ENDCOMPOSITION, 0, 0);
  SendMessageW(handle, WM_CHAR, 0xd83c, 1);
  SendMessageW(other, WM_CHAR, 'A', 1);
  SendMessageW(handle, WM_CHAR, 0xdf0a, 1);
  SendMessageW(handle, WM_CHAR, 0x3042, 1);
  int commits = 0;
  int activations = 0;
  while (auto event = PollEvent()) {
    if (const auto *activation = event.GetIf<EventActivation>()) {
      CHECK(!event.Window() && activation->active == (activations == 0));
      ++activations;
    }
    CHECK(!event.IsType<EventComposition>());
    CHECK(!event.IsType<EventTouch>() && !event.IsType<EventPen>());
    if (const auto *text = event.GetIf<EventText>()) {
      CHECK(event.Window() == (commits == 0 ? second.Id() : first.Id()));
      CHECK(text->text == (commits == 0 ? "A" : commits == 1 ? "🌊" : "あ"));
      ++commits;
    }
  }
  CHECK(commits == 3);
  CHECK(activations == 2);

  // Keep the native VK and extended scan values alongside the portable
  // identity. Repeat and release must not trigger the default shortcut.
  SendMessageW(handle, WM_KEYDOWN, VK_ESCAPE, 1 | (1 << 16));
  CHECK(first.Input().Pressed(Key::Escape) && first.Input().Pressed(PhysicalKey::Escape));
  SendMessageW(handle, WM_KEYDOWN, VK_ESCAPE, 1 | (1 << 16) | (1 << 30));
  SendMessageW(handle, WM_KEYUP, VK_ESCAPE, 1 | (1 << 16) | (1 << 30));
  CHECK(!first.Input().Pressed(Key::Escape));
  int transitions{};
  while (auto event = PollEvent()) {
    if (const auto *key = event.GetIf<EventKey>()) {
      CHECK(key->scanCode == 1 && key->keyCode == VK_ESCAPE);
      CHECK(key->key == Key::Escape && key->physical == PhysicalKey::Escape);
      CHECK(key->pressed == (transitions < 2) && key->repeated == (transitions == 1));
      CHECK(Shortcut{ Key::Escape, key->modifiers }.Matches(*key) == (transitions == 0));
      ++transitions;
    }
  }
  CHECK(transitions == 3);
  CheckPrompts();
}
