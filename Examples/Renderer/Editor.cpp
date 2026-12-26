#include "Document.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

#include <Dune/Renderer.hpp>
#include <Dune/Window.hpp>

namespace {
using namespace dune;

// A small single-document editor. Only committed text belongs in the buffer.
class Editor {
public:
  void Run(bool once) {
    if (window.Capabilities().sizeLimits) {
      (void)window.SetSizeLimits({ 300, 180 });
    }
    (void)window.SetCursor(Cursor::Text);
    Draw();
    if (once) {
      return;
    }
    while (const auto event = WaitEvent()) {
      const auto *key = event.GetIf<EventKey>();
      if (promptFailed && key && Shortcut{ Key::Escape, Modifier::Shift }.Matches(*key)) {
        break;
      }
      if (event.IsType<EventQuit>() || event.IsType<EventWindowCloseRequest>()) {
        if (buffer.Text() == saved || SaveOrDiscard(true)) {
          break;
        }
        continue;
      }
      if (key && Shortcut{ Key::S, Modifier::Primary }.Matches(*key)) {
        if (SaveOrDiscard(false)) {
          saved = buffer.Text();
        }
        continue;
      }
      if (auto focus = event.GetIf<EventFocus>()) {
        focused = focus->focused;
        dragging = false;
      }
      if (input.Preedit().empty() && Navigate(event)) {
        Draw();
        continue;
      }
      if (auto handled = input.Handle(buffer, event); !handled) {
        std::cerr << handled.error().Message() << '\n';
      } else if (*handled) {
        upstream = false;
      } else if (!event.IsType<EventWindowResized>() && !event.IsType<EventScaleChanged>() &&
                 !event.IsType<EventWindowExposed>() && !event.IsType<EventFocus>() &&
                 !event.IsType<EventWindowRestored>()) {
        continue;
      }
      Draw();
    }
  }

private:
#ifdef __APPLE__
  static constexpr std::string_view title = "Dune Editor   ·   Command+S to save a copy";
#else
  static constexpr std::string_view title = "Dune Editor   ·   Ctrl+S to save a copy";
#endif

  bool SaveOrDiscard(bool closing) {
    dragging = false;
    const DialogSelection<SaveDecision> decision =
        closing ? SaveDiscardCancelDialog(window, { "Unsaved note", "Save changes before closing?" })
                : DialogSelection<SaveDecision>{ SaveDecision::Save };
    promptFailed = !decision;
    const auto result = example::CanClose(buffer.Text(), decision, [&] {
      FileDialogOptions options;
      options.title = "Save note as";
      options.suggestedName = "Note.txt";
      return SaveFileDialog(window, options);
    });
    if (!result) {
      std::cerr << result.error().Message() << '\n';
      (void)window.SetTitle(promptFailed ? "Close prompt unavailable   ·   Shift+Escape to discard and exit"
                                         : "Save failed   ·   Your note is still open");
      return false;
    }
    (void)window.SetTitle(title);
    return *result;
  }

  TextCaret Caret() const {
    return { buffer.Selection().caret, upstream };
  }

  bool Select(std::optional<TextCaret> next, bool extend) {
    if (!next) {
      return false;
    }
    if (auto result = buffer.Select(extend ? buffer.Selection().anchor : next->offset, next->offset);
        !result) {
      return false;
    }
    upstream = next->upstream;
    return true;
  }

  bool Pick(Point2f point, bool extend) {
    const auto size = layout->Size();
    point = point * scale - origin;
    if (point.y >= size.y) {
      return Select(TextCaret{ buffer.Text().size() }, extend);
    }
    point.x = std::clamp(point.x, 0.f, static_cast<float>(size.x) - .5f);
    point.y = std::max(0.f, point.y);
    return Select(layout->HitTestUtf8(point), extend);
  }

  bool Navigate(const Event &event) {
    if (!layout) {
      return false;
    }
    if (auto button = event.GetIf<EventMouseButton>(); button && button->button == MouseButton::Left) {
      dragging = button->pressed;
      return dragging && Pick(button->position, window.Input().Modifiers().Contains(Modifier::Shift));
    }
    if (auto move = event.GetIf<EventMouseMoved>(); move && dragging) {
      return Pick(move->position, true);
    }
    const auto *key = event.GetIf<EventKey>();
    if (!key || !key->pressed) {
      return false;
    }
    auto mods = key->modifiers;
    const bool extend = mods.Contains(Modifier::Shift);
    if (mods.Set(Modifier::CapsLock, false).Set(Modifier::Shift, false)) {
      return false;
    }
    if (key->key == Key::Left || key->key == Key::Right) {
      if (!extend && !buffer.Selection().Empty()) {
        return false; // Let TextInput collapse the selection.
      }
      const auto direction = key->key == Key::Left ? CaretDirection::Left : CaretDirection::Right;
      return Select(layout->MoveCaret(Caret(), direction), extend);
    }
    if (key->key == Key::Up || key->key == Key::Down || key->key == Key::Home || key->key == Key::End) {
      const auto caret = layout->CaretBounds(Caret());
      if (!caret) {
        return false;
      }
      const auto lines = layout->Lines();
      auto line = std::ranges::find_if(lines, [&](const TextLine &row) { return row.bounds.y == caret->y; });
      if (line == lines.end()) {
        return false;
      }
      if (key->key == Key::Home || key->key == Key::End) {
        return Select(key->key == Key::Home ? TextCaret{ line->start } : TextCaret{ line->end, true },
                      extend);
      }
      if (key->key == Key::Up && line != lines.begin()) {
        --line;
      } else if (key->key == Key::Down && line + 1 != lines.end()) {
        ++line;
      }
      const auto x = std::clamp(caret->x, 0.f, static_cast<float>(layout->Size().x) - .5f);
      return Select(layout->HitTestUtf8({ x, line->bounds.y + line->bounds.height * .5f }), extend);
    }
    return false;
  }

  std::expected<Texture, Error> RenderText(const std::expected<TextLayout, Error> &run) {
    if (!run) {
      return std::unexpected(run.error());
    }
    auto image = run->Rasterize();
    if (!image) {
      return std::unexpected(image.error());
    }
    return canvas.CreateTexture(*image);
  }

  void EndFrame() {
    if (auto result = canvas.EndFrame(); !result) {
      throw std::runtime_error(result.error().Message());
    }
  }

  void Draw() {
    const auto pixels = window.FramebufferSize();
    if (!pixels.x || !pixels.y) {
      return;
    }
    scale = window.ContentScale();
    const float pad = std::round(24 * scale);
    const auto width = static_cast<unsigned>(std::max(1.f, pixels.x - 2 * pad));
    const TextStyle style{
      .pixelSize = 19 * scale, .width = width, .lineSpacing = 4 * scale, .color = { 31, 45, 65 }
    };
    if (!layout || source != buffer.Text() || previousWidth != width || previousScale != scale) {
      // The buffer can hold more lines than fit in a single texture. Keep undo available.
      auto next = LayoutText(buffer.Text(), style);
      auto texture = RenderText(next);
      if (!texture) {
        if (previousWidth == 0) {
          throw std::runtime_error(texture.error().Message());
        }
        std::cerr << texture.error().Message() << '\n';
        layout.reset();
        text.reset();
        dragging = false;
        (void)window.SetTitle("Dune Editor   ·   Cannot display text. Undo or resize to continue.");
        canvas.BeginFrame();
        canvas.Clear({ 249, 248, 244 });
        EndFrame();
        return;
      }
      if (!layout) {
        (void)window.SetTitle(title);
      }
      layout = std::move(*next);
      text = std::move(*texture);
      source = buffer.Text();
      previousWidth = width;
      previousScale = scale;
    }
    auto caret = layout->CaretBounds(Caret()).value();
    const auto available = std::max(caret.height, pixels.y - 2 * pad);
    scroll = std::clamp(scroll, caret.y - (available - caret.height), caret.y);
    scroll = std::clamp(scroll, 0.f, std::max(0.f, layout->Size().y - available));
    origin = { pad, pad - std::round(scroll) };
    caret.x += origin.x;
    caret.y += origin.y;
    if (window.Capabilities().textInputRect) {
      const auto result =
          window.SetTextInputRect({ caret.x / scale, caret.y / scale, 1, caret.height / scale });
      if (!result && result.error().Code() != ErrorCode::Unsupported) {
        std::cerr << result.error().Message() << '\n';
      }
    }
    std::optional<Texture> preview;
    if (!input.Preedit().empty()) {
      auto texture = RenderText(LayoutText(input.Preedit(), style));
      if (texture) {
        preview = std::move(*texture);
      } else {
        std::cerr << texture.error().Message() << '\n';
      }
    }
    canvas.BeginFrame();
    canvas.Clear({ 249, 248, 244 });
    const auto selection = buffer.Selection();
    const auto spans = layout->SelectionRects(selection.anchor, selection.caret);
    if (spans) {
      for (auto box : *spans) {
        box.x += origin.x;
        box.y += origin.y;
        canvas.FillRect(box, Color{ 182, 221, 242 });
      }
    }
    canvas.Draw({ *text, {}, origin });
    if (preview) {
      const float y = caret.y + caret.height;
      canvas.FillRect(
          { caret.x, y, static_cast<float>(preview->Size().x), static_cast<float>(preview->Size().y) },
          Color{ 255, 235, 174 });
      canvas.Draw({ *preview, {}, { caret.x, y } });
    }
    if (focused) {
      caret.width = std::max(1.f, scale);
      canvas.FillRect(caret, Color{ 0, 93, 131 });
    }
    EndFrame();
  }

  Window window{ title, 720, 440 };
  Renderer canvas{ window };
  TextBuffer buffer{
    "The morning tide\n\nSelect across lines and type to replace.\nCafé  •  שלום  •  東京  •  🌊\n",
    { .bytes = 65536 }
  };
  std::string saved{ buffer.Text() };
  bool promptFailed{};
  TextInput input;
  std::optional<TextLayout> layout;
  std::optional<Texture> text;
  std::string source;
  unsigned previousWidth{};
  float previousScale{}, scale{ 1 }, scroll{};
  Point2f origin{};
  bool upstream{}, dragging{}, focused{ true };
};
} // namespace

int main(int argc, char **argv) try {
  Editor editor;
  editor.Run(argc == 2 && std::string_view{ argv[1] } == "--once");
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
