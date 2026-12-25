#pragma once

#include <Dune/Core/TextBuffer.hpp>
#include <Dune/Window/Event.hpp>

namespace dune {
/// @addtogroup Window
/// @{

/// Editing commands for one focused field. Route its window's events once, in order, on the main thread.
/// Callers may intercept navigation keys for visual movement. The buffer remains independently owned.
class DUNE_WINDOW_API TextInput {
public:
  /// Handle text, composition, focus, logical movement, deletion and primary editing shortcuts.
  /// Returns true for handled input, false for unrelated events. Clipboard and buffer errors propagate.
  /// Enter inserts LF and Tab inserts a tab. Single control codes from native key translation are ignored.
  /// IME preview is separate from the buffer. Only committed text or editing commands change the document.
  [[nodiscard]] std::expected<bool, Error> Handle(TextBuffer &buffer, const Event &event);
  /// Transient UTF-8 preview, at most 65535 bytes. Borrow until the next event or cancellation.
  [[nodiscard]] std::string_view Preedit() const noexcept {
    return preedit;
  }
  /// Discard this field's preview when changing fields. Does not commit text or reset a system IME.
  void Cancel() noexcept {
    preedit.clear();
  }

private:
  std::string preedit;
};
/// @}
} // namespace dune
