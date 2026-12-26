#pragma once

#include <list>
#include <unordered_map>

#include <Dune/GUI/Frame.hpp>
#include <Dune/Renderer.hpp>

namespace dune::detail {
// Shared by live text layout and drawing on a single renderer identity.
struct GUIResources final : GUITextEngine {
  std::unordered_map<GUIId, Texture> images;
  std::expected<std::shared_ptr<const GUITextLayout>, Error> Layout(std::string_view text,
                                                                    const GUIFont &font) override;
  std::expected<void, Error> Render(Renderer &renderer, const GUIFrame &frame);

private:
  struct Shaped;
  struct Entry {
    std::string text;
    GUIFont font;
    std::shared_ptr<Shaped> shape;
    std::size_t cost{};
    std::optional<Texture> texture;
  };
  std::list<Entry> cache;
  std::size_t pixels{};

  std::expected<Entry *, Error> Find(std::string_view text, const GUIFont &font,
                                     std::optional<Entry> &temporary);
};
} // namespace dune::detail
