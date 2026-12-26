#include "Check.hpp"

#include <Dune/GUI.hpp>
#include <Dune/Renderer.hpp>

int main(int argc, char **) {
  using namespace dune;
  Window window{ "Dune GUI presentation", 360, 200 };
  GUIContext ui;
  constexpr std::string_view sample = "Wide WWW and narrow iii";
  ui.BeginFrame(window);
  const auto fallback = ui.Measure(sample, 96);
  CHECK(!ui.EndFrame().error);
  Renderer canvas{ window, argc > 1 ? RendererBackend::Auto : RendererBackend::Software };
  auto bridge = GUIAccessibility::Create(window);
  if (!bridge) {
    std::cerr << bridge.error().Message() << '\n';
    CHECK(bridge.error().Code() == ErrorCode::Unsupported);
  }
  TextBuffer name{ "日本" };
  for (int i = 0; i < 4; ++i) {
    while (PollEvent()) {
    }
    if (bridge) {
      bridge->Dispatch(ui);
    }
    std::array events{ Event{ window.Id(), EventComposition{ i == 1 ? "入力" : "" } } };
    ui.BeginFrame(window, events);
    const auto measured = ui.Measure(sample, 96);
    const auto style = ui.Style();
    auto layout = canvas.GUIText().Layout(sample, { style.font, style.fontSize, 96, window.ContentScale() });
    if (layout) {
      CHECK(measured == (*layout)->Size());
    } else {
      CHECK(layout.error().Code() == ErrorCode::Unsupported);
    }
    ui.BeginPanel("Form", { 20, 15, 320, 170 });
    if (!i) {
      ui.Focus(ui.Id("Name"));
    }
    ui.TextField("Name", name);
    ui.Button("Apply");
    ui.EndGroup();
    auto frame = ui.EndFrame();
    CHECK(frame.candidate && frame.scale == window.ContentScale());
    CHECK(frame.consumed[0] && name.Text() == "日本");
    CHECK(!frame.error || frame.error->Code() == ErrorCode::Unsupported);
    CHECK(layout || frame.error);
    if (bridge) {
      CHECK(bridge->Publish(frame));
    }
    canvas.BeginFrame();
    canvas.Clear(Color::Blue);
    canvas.FillCircle({ 100, 80 }, 50, Color::White);
    auto result = canvas.DrawGUI(ui);
    if (!result && result.error().Code() == ErrorCode::Unsupported) {
      CHECK(canvas.EndFrame());
      return 77;
    }
    CHECK(result);
    CHECK(canvas.EndFrame());
  }
  // An explicit engine still wins over the presenter.
  struct Unavailable final : GUITextEngine {
    std::expected<std::shared_ptr<const GUITextLayout>, Error> Layout(std::string_view,
                                                                      const GUIFont &) override {
      return std::unexpected(Error{ ErrorCode::Unsupported, "Explicit text provider" });
    }
  } unavailable;
  ui.BeginFrame(window, {}, &unavailable);
  CHECK(ui.Measure(sample, 96) == fallback);
  CHECK(ui.EndFrame().error.value().Message() == "Explicit text provider");

  // A move preserves the window association. A submission in progress holds the provider through EndFrame.
  Renderer moved{ std::move(canvas) };
  ui.BeginFrame(window);
  const auto style = ui.Style();
  const GUIFont font{ style.font, style.fontSize, 96, window.ContentScale() };
  const auto shaped = moved.GUIText().Layout(sample, font).value()->Size();
  moved = Renderer{ Size2u{ 32, 32 } };
  CHECK(ui.Measure(sample, 96) == shaped);
  CHECK(!ui.EndFrame().error);
  ui.BeginFrame(window);
  CHECK(ui.Measure(sample, 96) == fallback);
  CHECK(!ui.EndFrame().error);
}
