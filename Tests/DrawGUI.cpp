#include "../Examples/Renderer/Backend.hpp"
#include "GUIReplay.hpp"

#include <Dune/Renderer.hpp>

using namespace replay;

namespace {
void SegmentPixels(Renderer &renderer) {
  GUIContext ui{ { .style = { .normal = Color::Red, .selected = Color::Green, .focused = Color::Blue },
                   .reducedMotion = true } };
  constexpr std::string_view labels[]{ "", "", "" };
  std::size_t selected = 1;
  for (const float scale : { 1.f, 1.25f, 1.5f, 2.f }) {
    auto input = Frame({}, 0, { 180, 100 });
    input.scale = scale;
    ui.BeginFrame(input);
    ui.SegmentedControl("Mode", labels, selected, { .bounds = Rectf{ 4.5f, 6.25f, 167, 32 } });
    const auto frame = ui.EndFrame();
    CHECK(!frame.error && frame.elements.size() == 3);
    renderer.BeginFrame();
    renderer.Clear(Color::White);
    CHECK(renderer.DrawGUI(ui));
    CHECK(renderer.EndFrame());
    const auto pixels = renderer.ReadPixels().value();
    // Both shared edges must have a single accent rule, with no gaps or duplicate dividers.
    const auto row = static_cast<unsigned>(22 * scale) * pixels.Size().x;
    const auto stroke = static_cast<int>(std::round(scale));
    for (unsigned i : { 1u, 2u }) {
      const auto x = static_cast<int>(std::ceil(frame.elements[i].bounds.x * scale - .5f));
      CHECK(pixels.Pixels()[row + x - 1] == (i == 1 ? Color::Red : Color::Green));
      for (int j = 0; j < stroke; ++j) {
        CHECK(pixels.Pixels()[row + x + j] == Color::Blue);
      }
      CHECK(pixels.Pixels()[row + x + stroke] == (i == 1 ? Color::Green : Color::Red));
    }
  }
}

void FocusPixels(Renderer &renderer) {
  GUIContext ui{ { .style = { .normal = Color::Green, .focused = Color::Red }, .reducedMotion = true } };
  constexpr Rectf bounds{ 4.5f, 6.25f, 167, 32 };
  for (const float scale : { 1.f, 1.25f, 1.5f, 2.f }) {
    auto input = Frame({}, 0, { 180, 100 });
    input.scale = scale;
    ui.BeginFrame(input);
    ui.BeginGroup("Group", bounds);
    ui.Focus(ui.Id("button"));
    ui.Button("", { .key = "button" });
    ui.EndGroup();
    CHECK(ui.EndFrame().elements.front().focused);
    renderer.BeginFrame();
    renderer.Clear(Color::White);
    CHECK(renderer.DrawGUI(ui));
    CHECK(renderer.EndFrame());
    const auto pixels = renderer.ReadPixels().value();
    // Both center lines cross two complete focus strokes even when the group clips at the button edge.
    const auto stroke = static_cast<unsigned>(std::round(2 * scale));
    auto check = [&](unsigned count, auto sample, auto inside) {
      unsigned edges = 0;
      for (unsigned i = 0; i < count; ++i) {
        const auto color = sample(i);
        if (!inside(i)) {
          CHECK(color == Color::White);
        } else if (i < stroke || !inside(i - stroke) || !inside(i + stroke)) {
          CHECK(color == Color::Red);
          ++edges;
        } else {
          CHECK(color == Color::Green);
        }
      }
      CHECK(edges == 2 * stroke);
    };
    const auto w = pixels.Size().x;
    const auto x = static_cast<unsigned>(80 * scale), y = static_cast<unsigned>(22 * scale);
    check(
        w, [&](unsigned i) { return pixels.Pixels()[y * w + i]; },
        [&](unsigned i) { return bounds.Contains({ (i + .5f) / scale, 22 }); });
    check(
        pixels.Size().y, [&](unsigned i) { return pixels.Pixels()[i * w + x]; },
        [&](unsigned i) { return bounds.Contains({ 80, (i + .5f) / scale }); });
  }
}

void SelectionPixels(Renderer &renderer) {
  GUIContext ui{ { .style = { .selection = Color::Green }, .reducedMotion = true } };
  TextBuffer text{ "M       M" };
  CHECK(text.Select(2, 7));
  for (const float scale : { 1.f, 1.25f, 1.5f, 2.f }) {
    auto input = Frame({}, 0, { 180, 100 });
    input.scale = scale;
    input.text = &renderer.GUIText();
    ui.BeginFrame(input);
    ui.Focus(ui.Id("Edit"));
    ui.TextField("Edit", text, GUIField::Search, {}, { .bounds = Rectf{ 5.5f, 6.25f, 162, 38 } });
    const auto frame = ui.EndFrame();
    CHECK(!frame.error && frame.candidate);
    const auto run = std::ranges::find(frame.draws, GUIDrawKind::Text, &GUIDraw::kind);
    CHECK(run != frame.draws.end());
    const auto layout = renderer.GUIText().Layout(run->text, run->font).value();
    const auto spans = layout->Selection(2, 7);
    CHECK(spans.size() == 1);
    // The chosen span contains only spaces. Match every pixel against native line geometry,
    // including the two edges where fractional backgrounds used to bleed into the field.
    const auto &r = spans.front();
    const auto x = std::round(run->bounds.x * scale), y = std::round(run->bounds.y * scale);
    CHECK(std::abs(y + layout->Size().y * scale * .5f - 25.25f * scale) <= 1.f);
    const Rectf expected{ x + r.x * scale, y + r.y * scale, r.width * scale, r.height * scale };
    renderer.BeginFrame();
    renderer.Clear(Color::White);
    CHECK(renderer.DrawGUI(ui));
    CHECK(renderer.EndFrame());
    const auto pixels = renderer.ReadPixels().value();
    for (unsigned row = 0; row < pixels.Size().y; ++row) {
      for (unsigned column = 0; column < pixels.Size().x; ++column) {
        const auto color = pixels.Pixels()[row * pixels.Size().x + column];
        CHECK((color == Color::Green) == expected.Contains({ column + .5f, row + .5f }));
      }
    }
  }
}
} // namespace

int main(int argc, char **argv) {
  auto backend = argc > 1 ? examples::Backend(argv[1]).value() : RendererBackend::Software;
  GUIContext ui;
  Renderer renderer{ Size2u{ 360, 200 }, backend };
  SegmentPixels(renderer);
  FocusPixels(renderer);
  auto icon = renderer.CreateTexture(Image{ { 20, 20 }, Color::Red }).value();
  renderer.BindGUIImage(1, icon);
  auto panel = [&](float scale) {
    auto input = Frame({}, 0, { 180, 100 });
    input.scale = scale;
    ui.BeginFrame(input);
    ui.BeginGroup("outer", { 10, 10, 110, 60 });
    ui.BeginGroup("inner", { 22, 20, 110, 36 });
    ui.Image(1, "Red", { .bounds = Rectf{ 0, 0, 180, 100 } });
    ui.EndGroup();
    ui.EndGroup();
    return ui.EndFrame();
  };
  renderer.BeginFrame();
  CHECK(renderer.DrawGUI(ui).error().Code() == ErrorCode::InvalidState);
  ui.BeginFrame(Frame());
  CHECK(renderer.DrawGUI(ui).error().Code() == ErrorCode::InvalidState);
  CHECK(ui.EndFrame().draws.empty());
  CHECK(renderer.DrawGUI(ui));
  ui.Cancel();
  CHECK(renderer.DrawGUI(ui).error().Code() == ErrorCode::InvalidState);
  CHECK(renderer.DrawGUI(GUIFrame{ .scale = 0 }).error().Code() == ErrorCode::InvalidArgument);
  CHECK(renderer.EndFrame());
  CHECK(renderer.DrawGUI(panel(1)).error().Code() == ErrorCode::InvalidState);
  CHECK(renderer.DrawGUI(ui).error().Code() == ErrorCode::InvalidState);
  for (float scale : { 1.f, 1.25f, 1.5f, 2.f }) {
    auto frame = panel(scale);
    auto target = renderer.CreateRenderTexture({ 360, 200 }).value();
    renderer.BeginFrame(target);
    renderer.Clear(Color::White);
    renderer.PushTransform(Transform2D::Translation({ 4, 6 }));
    renderer.PushClip({ 0, 0, 10, 10 });
    renderer.SetBlendMode(BlendMode::Replace);
    auto mask = renderer.CreateTexture(Image{ { 360, 200 }, Color::Transparent }).value();
    renderer.PushAlphaMask(mask);
    CHECK(!frame.error);
    CHECK(renderer.DrawGUI(ui));
    CHECK(renderer.WorldToScreen({ 1, 1 }) == Point2f{ 5, 7 });
    renderer.FillRect({ 0, 0, 2, 2 }, Color::Black);
    renderer.PopAlphaMask();
    renderer.FillRect({ 2, 0, 8, 2 }, Color::Transparent);
    renderer.PopClip();
    renderer.PopTransform();
    CHECK(renderer.EndFrame());
    auto pixels = renderer.ReadPixels(target.AsTexture()).value();
    auto at = [&](int x, int y) { return pixels.Pixels()[y * 360 + x]; };
    CHECK(at(4, 6) == Color::White && at(6, 6).a == 0 && at(12, 6) == Color::White);
    for (int y = 10; y < 150; ++y) {
      for (int x = 0; x < 300; ++x) {
        const bool inside = Rectf{ 22, 20, 98, 36 }.Contains({ (x + .5f) / scale, (y + .5f) / scale });
        CHECK(at(x, y) == (inside ? Color::Red : Color::White));
      }
    }
  }
  Renderer foreign{ Size2u{ 260, 180 } };
  for (auto *destination : { &renderer, &foreign }) {
    try {
      destination->BindGUIImage(destination == &renderer ? 0 : 1, icon);
      CHECK(false);
    } catch (const std::invalid_argument &) {
    }
  }
  foreign.BeginFrame();
  CHECK(foreign.DrawGUI(panel(1)).error().Code() == ErrorCode::InvalidArgument);
  foreign.FillRect({ 0, 0, 50, 50 }, Color::Blue);
  CHECK(foreign.EndFrame());
  CHECK(foreign.ReadPixels()->Pixels().front() == Color::Blue);
  renderer.UnbindGUIImage(1);
  renderer.UnbindGUIImage(1);
  renderer.BeginFrame();
  renderer.PushTransform(Transform2D::Translation({ 4, 6 }));
  CHECK(renderer.DrawGUI(panel(1)).error().Code() == ErrorCode::InvalidArgument);
  CHECK(renderer.WorldToScreen({ 1, 1 }) == Point2f{ 5, 7 });
  renderer.PopTransform();
  renderer.BindGUIImage(1, icon);
  CHECK(renderer.DrawGUI(ui));
  ui.BeginFrame(Frame());
  CHECK(renderer.DrawGUI(ui).error().Code() == ErrorCode::InvalidState);
  ui.Cancel();
  CHECK(renderer.DrawGUI(ui).error().Code() == ErrorCode::InvalidState);
  renderer.PushOverlay();
  renderer.PushOverlay();
  renderer.PopOverlay();
  renderer.PopOverlay();
  try {
    renderer.PopOverlay();
    CHECK(false);
  } catch (const std::logic_error &) {
  }
  CHECK(renderer.EndFrame());
  Renderer original{ std::move(renderer) };
  original.BeginFrame();
  CHECK(original.DrawGUI(panel(1)));
  CHECK(original.EndFrame());
  renderer = std::move(original);
  CHECK(!renderer.GUIText().Layout("invalid", { .size = -1 }));
  CHECK(renderer.GUIText().Layout("x", { .family = std::string(4097, 'a') }).error().Code() ==
        ErrorCode::LimitExceeded);
  auto geometry = renderer.GUIText().Layout("abc אבג end", { .size = 16, .scale = 1.5f });
  if (!geometry) {
    CHECK(geometry.error().Code() == ErrorCode::Unsupported);
    return 0;
  }
  SelectionPixels(renderer);
  CHECK((*geometry)->Selection(0, 6).size() >= 2);
  CHECK((*geometry)->Caret({ 1 }).height > 0 && (*geometry)->Move({}, true).offset == 1);
  CHECK((*geometry)->Hit({ 0, 0 }).offset == 0);
  CHECK(renderer.GUIText().Layout("", {}).value()->Hit({ -5, 800 }).offset == 0);
  std::weak_ptr<const GUITextLayout> large;
  {
    auto layout =
        renderer.GUIText().Layout("a\nb\nc\nd\ne\nf\ng\nh\ni\nj\nk\nl", { .size = 256, .width = 2048 });
    CHECK(layout && (*layout)->Size().y > 2048);
    large = *layout;
  }
  CHECK(large.expired());
  CHECK(renderer.GUIText().Layout("abc אבג end", { .size = 16, .scale = 1.5f }).value() == *geometry);
  TextBuffer text{ "abc אבג end" };
  CHECK(text.Select(0, 6));
  auto input = Frame({}, 0, { 240, 130 });
  input.scale = 1.5f;
  input.text = &renderer.GUIText();
  ui.BeginFrame(input);
  const auto selection = ui.Style().selection;
  ui.Focus(ui.Id("Edit"));
  ui.TextField("Edit", text, GUIField::Multiline);
  auto frame = ui.EndFrame();
  CHECK(!frame.error && frame.candidate && frame.candidate->x >= 10);
  auto selections =
      std::ranges::count_if(frame.draws, [](auto &draw) { return draw.kind == GUIDrawKind::Text; });
  CHECK(selections >= 3);
  renderer.BeginFrame();
  renderer.Clear(Color::Black);
  CHECK(renderer.DrawGUI(frame));
  CHECK(renderer.EndFrame());
  auto pixels = renderer.ReadPixels().value();
  CHECK(std::ranges::count(pixels.Pixels(), selection) > 40);
  foreign.BeginFrame();
  // Each renderer uploads its own text textures, even for the same frame.
  CHECK(foreign.DrawGUI(frame));
  CHECK(foreign.GUIText().Layout("abc אבג end", { .size = 16, .scale = 1.5f }).value() != *geometry);
  CHECK(foreign.EndFrame());
  Renderer moved{ std::move(renderer) };
  moved.BeginFrame();
  CHECK(moved.DrawGUI(frame));
  CHECK(moved.EndFrame());
  CHECK(moved.GUIText().Layout("abc אבג end", { .size = 16, .scale = 1.5f }).value() == *geometry);
}
