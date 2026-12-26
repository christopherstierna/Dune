#pragma once

#include <algorithm>
#include <array>
#include <stdexcept>

#include <Dune/GUI.hpp>
#include <Dune/Renderer.hpp>

namespace studio {
using namespace dune;
constexpr GUIId Materials = 51;
constexpr GUIId Preview = 101, Brand = 102;
constexpr std::array<std::string_view, 7> Names{ "Sea glass",  "Ochre", "Lavender", "Jade",
                                                 "Terracotta", "Slate", "Porcelain" };
constexpr std::array Colors{ Color{ 32, 154, 176 }, Color{ 239, 165, 55 }, Color{ 147, 124, 206 },
                             Color{ 40, 160, 119 }, Color{ 204, 90, 68 },  Color{ 66, 87, 123 },
                             Color{ 215, 206, 183 } };

struct Material {
  GUIId id;
  std::string name;
  Point2f position;
  Color color;
  float intensity = 68;
  bool active = true;
};

struct GraphData {
  std::vector<Material> materials;
  std::vector<GUILink> links;
  std::vector<GUIId> selected;
};

struct Graph {
  GraphData data{ { { 1, "Sea glass", { 30, 86 }, Colors[0] },
                    { 2, "Blue glaze", { 274, 156 }, Colors[5] },
                    { 3, "Porcelain", { 32, 303 }, Colors[6] },
                    { 4, "Output", { 438, 367 }, Colors[2] } },
                  { { 12, 21 }, { 32, 23 }, { 22, 41 } },
                  { 2 } };
  GUIId next = 5;
  GUIViewport view;
  bool fit = true;
  std::vector<GraphData> undo, redo;
  std::string message = "Drag a material from the library to the canvas.";
  Material *Selected() {
    if (data.selected.empty()) {
      return nullptr;
    }
    auto found = std::ranges::find(data.materials, data.selected.front(), &Material::id);
    return found == data.materials.end() ? nullptr : &*found;
  }
  void Save() {
    if (undo.size() == 40) {
      undo.erase(undo.begin());
    }
    undo.push_back(data);
    redo.clear();
  }
  void Undo() {
    if (undo.empty()) {
      return;
    }
    redo.push_back(std::move(data));
    data = std::move(undo.back());
    undo.pop_back();
    message = "Restored previous edit.";
  }
  void Redo() {
    if (redo.empty()) {
      return;
    }
    undo.push_back(std::move(data));
    data = std::move(redo.back());
    redo.pop_back();
    message = "Reapplied edit.";
  }
  void Insert(GUIId asset, Point2f position) {
    if (asset == 0 || asset > Names.size() || data.materials.size() >= 256) {
      message = "Cannot add material.";
      return;
    }
    Save();
    data.materials.push_back({ next, std::string(Names[asset - 1]), position, Colors[asset - 1] });
    data.selected = { next++ };
    message = "Added " + data.materials.back().name + ". Edit its properties in Inspector.";
  }
  void Apply(const GUIGraphEdit &edit) {
    if (edit.selection) {
      data.selected = *edit.selection;
    }
    if (edit.rejected) {
      message = "Choose an input and output of the same type.";
      return;
    }
    if (edit.moves.empty() && edit.remove.empty() && !edit.connect && !edit.disconnect) {
      return;
    }
    Save();
    for (auto move : edit.moves) {
      for (auto &node : data.materials) {
        if (node.id == move.id) {
          node.position = move.position;
        }
      }
    }
    if (edit.connect) {
      std::erase_if(data.links, [&](auto link) { return link.input == edit.connect->input; });
      data.links.push_back(*edit.connect);
    }
    if (edit.disconnect) {
      std::erase(data.links, *edit.disconnect);
    }
    for (auto id : edit.remove) {
      std::erase_if(data.materials, [&](auto &m) { return m.id == id; });
      std::erase_if(data.links, [&](auto link) { return link.input / 10 == id || link.output / 10 == id; });
      std::erase(data.selected, id);
    }
    message = "Graph updated.";
  }
  void Fit(Rectf canvas, std::span<const GUINode> nodes) {
    fit = false;
    view = {};
    if (nodes.empty()) {
      return;
    }
    Point2f low = nodes.front().position, high = low;
    for (const auto &node : nodes) {
      const auto body = node.Bounds();
      low = { std::min(low.x, body.x), std::min(low.y, body.y) };
      high = { std::max(high.x, body.x + body.width), std::max(high.y, body.y + body.height) };
    }
    view.zoom =
        std::clamp(std::min((canvas.width - 44) / (high.x - low.x), (canvas.height - 44) / (high.y - low.y)),
                   .25f, 1.25f);
    view.pan = (Point2f{ canvas.width, canvas.height } - (low + high) * view.zoom) * .5f;
  }
  void Draw(GUIContext &ui, Rectf canvas) {
    std::vector<std::array<GUIPin, 3>> pins(data.materials.size());
    std::vector<GUINode> nodes;
    for (std::size_t i = 0; i < data.materials.size(); ++i) {
      auto &material = data.materials[i];
      auto base = material.id * 10;
      pins[i] = { GUIPin{ base + 1, 1, "Base" }, GUIPin{ base + 3, 1, "Blend" },
                  GUIPin{ base + 2, 1, "Color" } };
      nodes.push_back({ material.id, material.name, material.position, 149, std::span{ pins[i] }.first(2),
                        std::span{ pins[i] }.last(1) });
    }
    if (fit) {
      Fit(canvas, nodes);
    }
    Apply(ui.NodeEditor("Materials", canvas, view, nodes, data.links, data.selected));
  }
};

// Shaded ceramic swatches are generated from the current inspector values.
inline Image Swatch(Color pigment, float intensity) {
  Image image{ { 384, 192 }, Color::Transparent };
  const auto light = Vector2f{ -.47f, -.58f };
  for (unsigned y = 0; y < 192; ++y) {
    for (unsigned x = 0; x < 384; ++x) {
      const float u = (static_cast<float>(x) - 192) / 82, v = (static_cast<float>(y) - 90) / 82;
      const float edge = 1 - u * u - v * v;
      const float shadow = std::exp(-.8f * u * u - 34 * (v - .94f) * (v - .94f));
      auto pixel = Color{ 0, 0, 0, static_cast<std::uint8_t>(72 * shadow) };
      if (edge > 0) {
        const float z = std::sqrt(edge);
        float diffuse = .64f + .37f * (u * light.x + v * light.y + z * .63f);
        const float highlight = std::pow(std::max(0.f, -.29f * u - .4f * v + .866f * z), 18.f);
        pixel = Lerp(Color{ 11, 20, 37 }, pigment, std::clamp(diffuse, 0.f, 1.f));
        pixel = Lerp(pixel, Color{ 250, 253, 255 },
                     std::clamp(highlight * .78f * intensity / 100 + .33f * std::pow(1 - z, 3.f), 0.f, 1.f));
        pixel.a = static_cast<std::uint8_t>(pigment.a * std::clamp(edge * 44, 0.f, 1.f));
      }
      image.Pixels()[y * 384 + x] = pixel;
    }
  }
  return image;
}
inline Image Logo() {
  Image icon{ { 64, 64 }, Color::Transparent };
  for (int y = 0; y < 64; ++y) {
    for (int x = 0; x < 64; ++x) {
      const float u = x / 64.f, v = y / 64.f;
      if (std::hypot(std::max(0.f, std::abs(u - .5f) - .23f), std::max(0.f, std::abs(v - .5f) - .23f)) >
          .26f) {
        continue;
      }
      auto color = Lerp(Color{ 0, 185, 194 }, Color{ 23, 72, 194 }, v);
      if (v > .55f - .18f * std::sin(5 * u) && v < .73f - .13f * std::sin(5 * u) && u > .13f && u < .87f) {
        color = Color::White;
      }
      icon.Pixels()[y * 64 + x] = color;
    }
  }
  return icon;
}
} // namespace studio
