# Edit a UTF-8 document

Link `Dune::Core` and include [`<Dune/Core/TextBuffer.hpp>`](../../Include/Dune/Core/TextBuffer.hpp). [TextBuffer](../Reference/Core/TextBuffer.md#textbuffer) owns a multiline document and an undo history. Use it in command-line tools, worker code or the UI thread. Synchronize concurrent changes to the same buffer.

## Replace a selection

For a ready-made field, submit the same buffer to [GUIContext::TextField](GUI.md#editing-text) on each frame. It handles composition, selection, clipboard shortcuts and undo. The buffer remains usable after the field disappears.

Run the [headless example](../../Examples/Core/Editing.cpp) from a checkout.

```sh
cmake --preset core
cmake --build --preset core --target DuneCoreEditing
Build/Presets/core/Examples/DuneCoreEditing
```

It replaces a selection on the second line, restores the selection with undo, redoes the edit and selects the entire 👩🏽‍💻 emoji in one step. If the terminal lacks an emoji font, the UTF-8 bytes are still preserved.

```cpp
#include <iostream>
#include <Dune/Core/TextBuffer.hpp>

int main() {
  dune::TextBuffer note{ "Hello,\nDune!" };
  if (!note.Select(11, 7)) {
    return 1;
  }
  if (auto result = note.Insert("世界"); !result) {
    std::cerr << result.error().Message() << '\n';
    return 1;
  }
  std::cout << note.Text() << '\n';
  if (note.Undo()) {
    std::cout << note.SelectedText() << '\n';
  }
}
```

The selection starts at anchor 11 with the active caret at 7. The interval `[7, 11)` contains `Dune`. Undo restores that selection, including its direction. Use `Select(i, i)` to place the caret and `Select(0, note.Text().size())` to select everything. Both `Text()` and `SelectedText()` borrow storage. Copy a view into a string before retaining it across changes, moves or destruction.

## Choose a boundary

All offsets count **UTF-8 bytes**. The first offset is zero and the last is `Text().size()`. `IsBoundary(offset)` checks whether a caret can stop there. A combining sequence, CRLF pair, flag or joined emoji can span several scalars. The buffer keeps the original bytes, including embedded NULs, without normalizing or changing line endings.

* `MoveLeft()` and `MoveRight()` step by one extended grapheme cluster in logical order. Pass `true` to extend from the same anchor. Without extension an existing selection first collapses toward the requested side.
* `MoveLeft(false, true)` and `MoveRight(false, true)` step by word. Each skips adjacent whitespace in the travel direction, then crosses one run of letters, numbers and connector punctuation or one other grapheme. Apostrophes between word characters stay inside the word. The first scalar classifies each cluster. This is a locale-independent editor convention. Languages with no spaces may need application-specific dictionary boundaries.
* `Backspace()` and `DeleteForward()` erase the selection, or one adjacent grapheme when the selection is empty. Pass `true` to use word steps. `Replace(begin, end, value)` and `Erase(begin, end)` take ordered endpoints. An edit that joins previously separate clusters leaves the caret at the next valid boundary.
* For forward scanning of known valid UTF-8, call `NextGrapheme(text, offset)` starting at zero until reaching the end. `PreviousGrapheme(text, offset)` scans backward from a known boundary. Both use the [Unicode 18.0 properties](../Development/ThirdPartyNotices.md#unicode-data) built into Core. Reverse navigation may inspect earlier scalars, including a preceding run of regional indicators.

For visual caret motion in mixed-direction or wrapped text use [Renderer text layout](Renderer.md#text-layout). Use [Window events](Window.md#mapping-inputs) to keep pre-edit composition outside the buffer. Insert each committed `EventText` once. Pass a whole clipboard paste to a single `Insert` call to undo it in one step.

## Bound the document and its history

The default [TextBufferLimits](../Reference/Core/TextBuffer.md#textbufferlimits) allow 16 MiB of text, 256 edits and 4 MiB of inserted plus removed bytes shared across undo and redo. Set them at construction. For example, `dune::TextBuffer note{ "", { .bytes = 65536, .historyEntries = 32 } };` limits the document to 64 KiB. For external files, also pass that limit to [ReadText](Core.md#read-and-replace-files) before loading.

Each edit that changes the document discards redo and evicts the oldest edits as needed. If a single accepted edit exceeds the history budget, it clears the history. Setting either history limit to zero disables recording. Selection changes alone keep history. `Undo()` and `Redo()` return false when no corresponding edit exists.

For external data construct an empty buffer and call `SetText`. Success clears both histories and resets the caret to zero. A rejected operation preserves text, selection and history. Invalid offsets produce `InvalidArgument`, oversized results produce `LimitExceeded` and malformed UTF-8 produces `InvalidData`. The convenience constructor instead throws `std::length_error` or `std::invalid_argument` for invalid initial content. See the [regression tests](../../Tests/TextBuffer.cpp) for examples.
