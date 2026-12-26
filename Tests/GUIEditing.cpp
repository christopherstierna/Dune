#include "GUIReplay.hpp"
using namespace replay;

namespace {
void FieldGeometry() {
  GUIContext ui{ { .style = { .selection = Color::Red } } };
  for (const float scale : { 1.f, 1.25f, 1.5f, 2.f }) {
    auto input = Frame();
    input.scale = scale;
    for (const auto field : { GUIField::SingleLine, GUIField::Search, GUIField::Password }) {
      for (const auto height : { 26.f, 40.f }) {
        const Rectf bounds{ 10.5f, 7.25f, 160, height };
        TextBuffer text{ "abcd" };
        CHECK(text.Select(1, 3));
        ui.BeginFrame(input);
        const auto style = ui.Style();
        const float line = ui.Measure("abcd").y;
        ui.Focus(ui.Id("Edit"));
        ui.TextField("Edit", text, field, {}, { .bounds = bounds });
        const auto frame = ui.EndFrame();
        CHECK(!frame.error && frame.candidate);
        const auto bar = *frame.candidate;
        const auto ink = std::ranges::find(frame.draws, GUIDrawKind::Text, &GUIDraw::kind);
        const auto selection = std::ranges::find(frame.draws, style.selection, &GUIDraw::color);
        CHECK(ink != frame.draws.end() && selection != frame.draws.end());
        const auto r = selection->bounds;
        CHECK(Near(r.y, ink->bounds.y) && Near(r.y, bar.y) && Near(r.height, bar.height));
        CHECK(Near(r.x + r.width, bar.x) && std::abs(r.height - line) * scale <= .51f);
        CHECK(std::abs((r.y + r.height * .5f) - (bounds.y + height * .5f)) * scale <= 1.f);
      }
    }

    // At the end of a horizontally scrolled field, the whole caret remains visible.
    TextBuffer longText{ "abcdefghijklmnopqrst" };
    CHECK(longText.Select(0, longText.Text().size()));
    ui.BeginFrame(input);
    ui.Focus(ui.Id("Edit"));
    ui.TextField("Edit", longText, GUIField::SingleLine, {}, { .bounds = Rectf{ 5.5f, 4, 80, 32 } });
    const auto scrolled = ui.EndFrame();
    CHECK(scrolled.candidate && Near(scrolled.candidate->width * scale, std::round(scale)));

    // The full block fits in a compact field when some of the requested padding is released.
    TextBuffer lines{ "a\nb\nc" };
    CHECK(lines.Select(0, lines.Text().size()));
    ui.BeginFrame(input);
    const float height = ui.Measure(lines.Text()).y + 6;
    ui.Focus(ui.Id("Edit"));
    ui.TextField("Edit", lines, GUIField::Multiline, {}, { .bounds = Rectf{ 10, 4, 160, height } });
    const auto compact = ui.EndFrame();
    CHECK(compact.candidate);
    unsigned rows = 0;
    float bottom = 0;
    for (const auto &draw : compact.draws) {
      if (draw.color == Color::Red) {
        CHECK(draw.bounds.y >= draw.clip.y - .001f);
        CHECK(draw.bounds.y + draw.bounds.height <= draw.clip.y + draw.clip.height + .001f);
        CHECK(!rows || Near(draw.bounds.y, bottom));
        bottom = draw.bounds.y + draw.bounds.height;
        ++rows;
      }
    }
    CHECK(rows == 3);

    // A multiline hint belongs on the first line at the insertion point.
    TextBuffer empty;
    ui.BeginFrame(input);
    ui.Focus(ui.Id("Edit"));
    ui.TextField("Edit", empty, GUIField::Multiline, "Hint");
    const auto frame = ui.EndFrame();
    const auto hint = std::ranges::find(frame.draws, GUIDrawKind::Text, &GUIDraw::kind);
    CHECK(frame.candidate && hint != frame.draws.end());
    CHECK(Near(hint->bounds.y, frame.candidate->y));
  }
}
} // namespace

int main() {
  FieldGeometry();
  {
    GUIContext form;
    TextBuffer name;
    auto submit = [&](std::initializer_list<Event> events) {
      form.BeginFrame(Frame(events));
      form.TextField("Name", name);
      return form.EndFrame();
    };
    submit({});
    auto click = submit({ Text("scene"), Press(12, 12), Release(12, 12), Text("field") });
    CHECK(name.Text() == "field" && !click.consumed[0] && click.consumed[3]);
    submit({ Press(20, 200), Release(20, 200) });
    auto tab = submit({ Preview("scene"), Down(Key::Tab), Down(Key::End), Text("!") });
    CHECK(name.Text() == "field!" && !tab.consumed[0] && tab.consumed[1] && tab.consumed[3]);
    form.Cancel();
    CHECK(name.SetText(""));
    auto initial = submit({ Press(12, 12), Release(12, 12), Text("first") });
    CHECK(name.Text() == "first" && initial.consumed[2]);
    submit({ Press(20, 200), Release(20, 200) });
    const Event beforeReflow[]{ Press(12, 12), Release(12, 12), Text("outside") };
    form.BeginFrame(Frame(beforeReflow));
    form.TextField("Name", name, GUIField::SingleLine, {}, { .bounds = Rectf{ 80, 90, 200, 30 } });
    auto shifted = form.EndFrame();
    CHECK(name.Text() == "first" && !shifted.focus && !shifted.capture && !shifted.consumed[2]);
    auto regained = submit({ Press(20, 200), Release(20, 200), Down(Key::Tab), Text("!") });
    CHECK(name.Text() == "first!" && regained.focus && regained.consumed[3]);
  }
  GUIContext ui;
  TextBuffer text;
  GUIEdit edit;
  auto field = [&](std::initializer_list<Event> events, GUIField type = GUIField::Multiline) {
    ui.BeginFrame(Frame(events));
    edit = ui.TextField("Edit", text, type, "Empty");
    ui.Button("Done");
    return ui.EndFrame();
  };
  auto initial = field({});
  CHECK(initial.elements.size() == 2 && initial.draws.back().text == "Done");
  auto id = initial.elements[0].id;
  CHECK(ui.Perform(id, GUIAction::Focus));
  auto preedit = field({ Preview("日本") });
  CHECK(text.Text().empty() && !edit.changed && preedit.candidate && preedit.consumed[0]);
  CHECK(std::ranges::any_of(preedit.draws, [](auto &draw) { return draw.text == "日本"; }));
  auto commit = field({ Text("日本"), Down(Key::Enter), Text("👍🏽") });
  CHECK(!commit.error && text.Text() == "日本\n👍🏽" && edit.changed);
  field({ Down(Key::Left, Modifier::Shift) });
  CHECK(text.SelectedText() == "👍🏽" && !edit.changed);
  field({ Text("👩🏽‍💻") });
  CHECK(text.Text() == "日本\n👩🏽‍💻");
  field({ Down(Key::Z, Modifier::Primary) });
  CHECK(text.SelectedText() == "👍🏽");
  field({ Down(Key::Y, Modifier::Primary) });
  CHECK(text.Text() == "日本\n👩🏽‍💻");
  field({ Down(Key::A, Modifier::Primary), Text("mix אבג") });
  CHECK(text.Text() == "mix אבג");
  field({ Down(Key::Enter) }, GUIField::SingleLine);
  CHECK(edit.submitted && !edit.changed);
  field({ Text("x\ny") }, GUIField::Search);
  CHECK(text.Text() == "mix אבג");
  field({ Press(11, 10), Move(27, 10), Release(27, 10) });
  CHECK(!text.Selection().Empty());
  CHECK(text.SetText(""));
  field({ Text("-1.2e"), Text("+7"), Text("a") }, GUIField::Numeric);
  CHECK(text.Text() == "-1.2e+7");
  field({ Down(Key::A, Modifier::Primary), Text("secret👍🏽"), Preview("秘密") }, GUIField::Password);
  auto masked = field({}, GUIField::Password);
  CHECK(masked.elements[0].role == GUIRole::Password && masked.elements[0].value.empty() && !masked.error);
  for (auto &draw : masked.draws) {
    CHECK(draw.text.find("secret") == std::string::npos && draw.text.find("秘密") == std::string::npos);
  }
  auto cut = field({ Preview(""), Down(Key::A, Modifier::Primary), Down(Key::X, Modifier::Primary) },
                   GUIField::Password);
  CHECK(!cut.error && text.Text() == "secret👍🏽");
  field({ Down(Key::Right), Down(Key::Left, Modifier::Shift) }, GUIField::Password);
  CHECK(text.SelectedText() == "👍🏽");
  CHECK(field({ Preview(std::string(65536, 'x')) }).error->Code() == ErrorCode::LimitExceeded);
  CHECK(field({ Text("\xff") }).error->Code() == ErrorCode::InvalidData);
  auto blur = field({ Preview("x"), { WindowKey, EventFocus{ false } } });
  CHECK(!blur.focus && !blur.candidate);
  CHECK(text.SetText("abc"));
  field({ { WindowKey, EventFocus{ true } }, Down(Key::Tab), Down(Key::Tab), Text("unrelated") });
  CHECK(text.Text() == "abc");
  CHECK(Find(field({}), "Done").focused);
  CHECK(ui.Perform(id, GUIAction::Focus));
  CHECK(text.SetText("a\nb\nc\nd\ne\nf\ng\nh\ni\nj\nk"));
  CHECK(text.Select(0, 0));
  CHECK(field({}).candidate);
  auto wheel = field({ Move(50, 50), { WindowKey, EventScroll{ { 0, -60 }, true } } });
  CHECK(wheel.consumed[1] && !wheel.candidate);
  CHECK(!field({}).candidate);
  CHECK(field({ Down(Key::Right) }).candidate);
  CHECK(!field({ Down(Key::F6) }).consumed[0]);
  const Event undo[] = { Text("hello"), Down(Key::Z, Modifier::Primary) };
  CHECK(text.SetText("abc"));
  ui.BeginFrame(Frame());
  ui.TextField("Edit", text);
  ui.Button("Undo", { .shortcut = Shortcut{ Key::Z, Modifier::Primary } });
  CHECK(!ui.EndFrame().error);
  ui.BeginFrame(Frame(undo));
  ui.TextField("Edit", text);
  CHECK(!ui.Button("Undo", { .shortcut = Shortcut{ Key::Z, Modifier::Primary } }));
  CHECK(!ui.EndFrame().error && text.Text() == "abc");
  std::string clipboard;
  auto replay = [&](std::initializer_list<Event> events, GUIField type = GUIField::Multiline) {
    auto input = Frame(events);
    input.clipboard = &clipboard;
    ui.BeginFrame(input);
    edit = ui.TextField("Edit", text, type);
    return ui.EndFrame();
  };
  CHECK(!replay({ Down(Key::A, Modifier::Primary), Down(Key::C, Modifier::Primary) }).error);
  CHECK(clipboard == "abc" && !edit.changed);
  clipboard = "東京\nمرحبا";
  CHECK(!replay({ Down(Key::V, Modifier::Primary) }).error);
  CHECK(text.Text() == clipboard && edit.changed);
  replay({ Down(Key::Z, Modifier::Primary) });
  CHECK(text.Text() == "abc" && text.SelectedText() == "abc");
  replay({ Down(Key::X, Modifier::Primary) });
  CHECK(text.Text().empty() && clipboard == "abc");
  clipboard = "3.4.5";
  replay({ Down(Key::V, Modifier::Primary) }, GUIField::Numeric);
  CHECK(text.Text().empty() && !edit.changed);
  clipboard = "4.5";
  replay({ Down(Key::V, Modifier::Primary) }, GUIField::Numeric);
  CHECK(text.Text() == clipboard && edit.changed);
  clipboard = "unmodified";
  replay({ Down(Key::A, Modifier::Primary), Down(Key::X, Modifier::Primary) }, GUIField::Password);
  CHECK(clipboard == "unmodified" && text.Text() == "4.5");
  clipboard.assign(1048577, 'x');
  CHECK(replay({ Down(Key::V, Modifier::Primary) }).error->Code() == ErrorCode::LimitExceeded);
  CHECK(text.SetText("first line\nsecond line\nthird line\nfourth line"));
  auto selected = replay({ Down(Key::A, Modifier::Primary) });
  CHECK(!selected.error && selected.focus == id);
  const std::string original{ text.Text() };
  CHECK(text.SetText("The caller may replace its document after submission."));
  std::string_view previous;
  unsigned runs = 0;
  for (const auto &draw : selected.draws) {
    if (draw.kind == GUIDrawKind::Text) {
      CHECK(draw.text == original && (!runs || draw.text.data() == previous.data()));
      previous = draw.text;
      ++runs;
    }
  }
  CHECK(runs == 5);
  clipboard.pop_back();
  CHECK(text.SetText(clipboard) && text.Select(0, clipboard.size()));
  auto replacing = replay({ Preview("語") });
  CHECK(!replacing.error && replacing.candidate && text.Text() == clipboard);
  CHECK(std::ranges::any_of(replacing.draws, [](const auto &draw) { return draw.text == "語"; }));
  CHECK(text.Select(0, 0));
  auto excess = replay({ Preview("語") });
  CHECK(excess.error && excess.error->Code() == ErrorCode::LimitExceeded && text.Text() == clipboard);
}
