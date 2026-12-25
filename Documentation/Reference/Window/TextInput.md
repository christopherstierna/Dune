# TextInput · Dune Window

[API index](../README.md) · [Window guide](../../Modules/Window.md) · [Renderer/Editor example](../../../Examples/Renderer/Editor.cpp)

Link `Dune::Window` and include [`<Dune/Window/TextInput.hpp>`](../../../Include/Dune/Window/TextInput.hpp). Create and use windows on the main thread. A successful request can be asynchronous. Query capabilities before requesting optional operations. Unsupported operations return `ErrorCode::Unsupported`.

## TextInput

See [editing text](../../Modules/Window.md#editing-text) and [the multiline editor](../../../Examples/Renderer/Editor.cpp) for event routing and IME positioning.

```cpp
class TextInput
```

Editing commands for one focused field. Route its window's events once, in order, on the main thread. Callers may intercept navigation keys for visual movement. The buffer remains independently owned.

| Member | Contract |
| --- | --- |
| `std::expected<bool, Error> Handle(TextBuffer &buffer, const Event &event)` | Handle text, composition, focus, logical movement, deletion and primary editing shortcuts. Returns true for handled input, false for unrelated events. Clipboard and buffer errors propagate. Enter inserts LF and Tab inserts a tab. Single control codes from native key translation are ignored. IME preview is separate from the buffer. Only committed text or editing commands change the document. |
| `std::string_view Preedit() const noexcept` | Transient UTF-8 preview, at most 65535 bytes. Borrow until the next event or cancellation. |
| `void Cancel() noexcept` | Discard this field's preview when changing fields. Does not commit text or reset a system IME. |
