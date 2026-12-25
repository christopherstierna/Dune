#pragma once

// The entire scene is built from public Dune drawing commands. The planet's
// cloud bands and the paper grain are the only CPU-generated image data.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <expected>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include <Dune/Renderer.hpp>

namespace showcase {
using namespace dune;

constexpr Size2u Frame{ 1280, 720 };
constexpr Color Ink{ 29, 22, 52 };
constexpr Color Cream{ 255, 232, 161 };

// Fail at the operation that produced the error, including GPU submission.
template <class T> T Require(std::expected<T, Error> result) {
  if (!result) {
    throw std::runtime_error(result.error().Message());
  }
  if constexpr (!std::is_void_v<T>) {
    return std::move(*result);
  }
}

// The returned texture retains the completed target. Never sample an active target.
Texture Layer(Renderer &canvas, Size2u size, auto draw) {
  auto target = Require(canvas.CreateRenderTexture(size));
  canvas.BeginFrame(target);
  canvas.Clear(Color::Transparent);
  canvas.SetAntialiasing(true);
  draw();
  Require(canvas.EndFrame());
  return target.AsTexture();
}

// Fixed sequence so both backends see the same stars, clouds and rock detail.
class Random {
public:
  float Between(float minimum, float maximum) {
    state = state * 1664525u + 1013904223u;
    return std::lerp(minimum, maximum, static_cast<float>(state >> 8) / 16777216.f);
  }

private:
  std::uint32_t state = 701;
};

inline Color Mix(Color a, Color b, float t) {
  const auto channel = [t](float x, float y) {
    return static_cast<std::uint8_t>(std::lerp(x, y, std::clamp(t, 0.f, 1.f)) + .5f);
  };
  return { channel(a.r, b.r), channel(a.g, b.g), channel(a.b, b.b), channel(a.a, b.a) };
}

inline Texture Planet(Renderer &canvas) {
  Image globe{ { 600, 600 } };
  for (unsigned y = 0; y < 600; ++y) {
    for (unsigned x = 0; x < 600; ++x) {
      // Project a hemisphere onto the disk and light it from the sunset.
      const float u = (x - 299.5f) / 299, v = (y - 299.5f) / 299;
      const float depth = 1 - u * u - v * v;
      if (depth <= 0) {
        continue;
      }
      const float z = std::sqrt(depth);
      const float latitude = v - z * .23f + .012f * std::sin(12 * u + 20 * v);
      const float clouds = .15f * std::sin(16 * latitude) + .08f * std::sin(51 * latitude) +
                           .04f * std::sin(119 * latitude + 3 * u);
      const float light = .81f * v - .49f * u + .08f * z;
      auto color = Mix({ 68, 61, 127 }, { 238, 128, 132 }, .4f + .65f * light + clouds);
      color = Mix(color, { 255, 220, 147 }, (light - .48f) * 2 + clouds);
      color = Mix(color, { 255, 230, 190 }, .84f * std::pow(1 - z, 5.f));
      globe.At({ x, y }) = color;
    }
  }
  auto texture = Require(canvas.CreateTexture(globe));
  Require(canvas.GenerateMipmaps(texture));
  return texture;
}

inline Texture Rings(Renderer &canvas) {
  return Layer(canvas, { 680, 144 }, [&] {
    canvas.PushTransform(Transform2D::Translation({ 340, 72 }) * Transform2D::Scaling({ 1, .21f }));
    // Cut out each annulus before drawing the next one inside it.
    const auto band = [&](float radius, float width, Color color) {
      canvas.FillCircle({}, radius, color);
      canvas.SetBlendMode(BlendMode::DestinationOut);
      canvas.FillCircle({}, radius - width, Color::White);
      canvas.SetBlendMode(BlendMode::SourceOver);
    };
    band(335, 2, { 255, 229, 187, 190 });
    band(323, 18, { 255, 204, 170, 104 });
    band(302, 5, Cream);
    band(292, 37, { 255, 203, 150, 196 });
    band(254, 3, Cream);
    band(242, 22, { 247, 158, 158, 136 });
    band(214, 4, { 255, 230, 181, 190 });
    canvas.PopTransform();
  });
}

inline void Star(Renderer &canvas, Vector2f point, float size) {
  canvas.PushTransform(Transform2D::Translation(point) * Transform2D::Scaling({ size, size }));
  constexpr std::array corners{ Vector2f{ 0, -1 },      Vector2f{ .13f, -.15f }, Vector2f{ .65f, 0 },
                                Vector2f{ .13f, .15f }, Vector2f{ 0, 1 },        Vector2f{ -.13f, .15f },
                                Vector2f{ -.65f, 0 },   Vector2f{ -.13f, -.15f } };
  canvas.FillPolygon(corners, Cream);
  canvas.PopTransform();
}

inline void Sky(Renderer &canvas, const Texture &planet, const Texture &rings) {
  canvas.FillRect({ 0, 0, 1280, 255 },
                  LinearGradient{ { 0, 0 }, { 0, 255 }, { 21, 29, 72 }, { 177, 94, 143 } });
  canvas.FillRect({ 0, 255, 1280, 465 },
                  LinearGradient{ { 0, 255 }, { 0, 431 }, { 177, 94, 143 }, { 255, 169, 108 } });
  constexpr Vector2f sun{ 631, 404 };
  canvas.SetBlendMode(BlendMode::Screen);
  canvas.FillCircle(sun, 463, RadialGradient{ sun, 463, { 255, 183, 74 }, { 246, 55, 33, 0 } });
  Random random;
  for (int i = 0; i < 245; ++i) {
    const Vector2f p{ random.Between(0, 1280), random.Between(0, 293) };
    const float r = random.Between(.4f, 1.45f);
    canvas.FillCircle(p, r, Mix({ 247, 224, 202, 200 }, { 255, 210, 192, 40 }, p.y / 300));
    if (i % 25 == 0) {
      Star(canvas, p, r * 5);
    }
  }
  canvas.SetBlendMode(BlendMode::SourceOver);
  canvas.PushTransform(Transform2D::Translation({ 862, 204 }) * Transform2D::Rotation(-.32f));
  canvas.FillCircle({}, 193, RadialGradient{ {}, 193, { 255, 146, 132, 192 }, { 240, 104, 151, 0 } });
  // Atlas subregions place the far half of the rings behind the globe.
  canvas.Draw(Sprite{ .texture = rings,
                      .source = Rectu{ 0, 0, 680, 72 },
                      .position = { -340, -72 },
                      .filter = TextureFilter::Linear });
  canvas.Draw(Sprite{
      .texture = planet, .origin = { 300, 300 }, .scale = { .5f, .5f }, .filter = TextureFilter::Trilinear });
  canvas.Draw(Sprite{ .texture = rings,
                      .source = Rectu{ 0, 72, 680, 72 },
                      .position = { -340, 0 },
                      .filter = TextureFilter::Linear });
  canvas.PopTransform();

  canvas.FillCircle({ 584, 106 }, 23,
                    RadialGradient{ { 573, 126 }, 36, { 255, 222, 164 }, { 113, 77, 144 } });
  canvas.SetBlendMode(BlendMode::Add);
  canvas.FillCircle(sun, 130, RadialGradient{ sun, 130, { 255, 130, 73, 127 }, { 255, 120, 55, 0 } });
  canvas.SetBlendMode(BlendMode::SourceOver);
  canvas.FillCircle(sun, 57, Color{ 255, 255, 222 });
  // Wind-swept cloud banks with thin sunlit edges.
  for (int i = 0; i < 21; ++i) {
    const float x = random.Between(-100, 1330), y = random.Between(251, 406);
    const float w = random.Between(46, 247), h = random.Between(2, 14);
    Path cloud{ { x - w, y } };
    cloud.CubicTo({ x - w * .4f, y - 2 }, { x - w * .45f, y - h }, { x, y - h }, 6)
        .CubicTo({ x + w * .23f, y - h }, { x + w * .19f, y - 3 }, { x + w, y }, 6);
    canvas.FillPolygon(
        cloud.Points(),
        LinearGradient{ { x, y - h }, { x, y }, { 255, 140, 124, 81 }, { 255, 223, 152, 144 } });
    canvas.FillEllipse({ x - w * .2f, y + 3 }, { w * .35f, .8f }, Color{ 255, 221, 152, 146 });
  }
}

// Jagged silhouettes in successively deeper colors establish aerial perspective.
inline void Mountains(Renderer &canvas, Random &random) {
  constexpr std::array palette{ Color{ 234, 130, 113 }, Color{ 202, 92, 102 }, Color{ 147, 66, 94 } };
  for (unsigned i = 0; i < palette.size(); ++i) {
    const float base = 438.f + 27 * i;
    Path ridge{ { 0, base + 31 } };
    for (int x = 0; x <= 1280; x += 16) {
      const auto offset = std::abs(x - 631) / 630.f;
      const float height = (42 + i * 18) * offset + 11 * std::sin(.028f * x + 3 * i);
      ridge.LineTo({ static_cast<float>(x), base - height - random.Between(6, 25) });
    }
    ridge.LineTo({ 1280, base + 31 });
    canvas.FillPolygon(
        ridge.Points(),
        LinearGradient{ { 0, base - 52 }, { 0, base }, palette[i], Mix(palette[i], Cream, .28f) });
  }
}

// A stepped sandstone butte. Its lit edge always faces the setting sun.
inline void Butte(Renderer &canvas, Vector2f foot, float width, float height, Color stone, Color light) {
  canvas.PushTransform(Transform2D::Translation(foot) *
                       Transform2D::Scaling({ foot.x < 631 ? width : -width, height }));
  constexpr std::array outline{ Vector2f{ -.81f, 0 },    Vector2f{ -.42f, -.19f }, Vector2f{ -.36f, -.57f },
                                Vector2f{ -.27f, -.6f }, Vector2f{ -.22f, -.92f }, Vector2f{ -.16f, -.93f },
                                Vector2f{ -.12f, -1 },   Vector2f{ .24f, -1 },     Vector2f{ .26f, -.95f },
                                Vector2f{ .31f, -.94f }, Vector2f{ .32f, -.35f },  Vector2f{ .44f, -.32f },
                                Vector2f{ .49f, -.19f }, Vector2f{ .94f, 0 } };
  canvas.FillPolygon(outline, LinearGradient{ { 0, -1 }, {}, stone, Mix(stone, light, .3f) });
  canvas.PushClipPath(outline);
  constexpr std::array face{ Vector2f{ .08f, -1 },    Vector2f{ .11f, -.62f }, Vector2f{ .19f, -.56f },
                             Vector2f{ .16f, -.28f }, Vector2f{ .42f, 0 },     Vector2f{ 1, 0 },
                             Vector2f{ 1, -1 } };
  canvas.FillPolygon(face, LinearGradient{ { 0, -1 }, {}, light, Mix(stone, light, .48f) });
  for (float x : { -.23f, -.09f, .03f, .23f }) {
    canvas.FillTriangle({ x, -1 }, { x + .036f, -1 }, { x + .02f, -.1f }, Color{ 50, 20, 64, 87 });
  }
  for (float y : { -.94f, -.71f, -.68f, -.35f, -.32f, -.28f, -.14f }) {
    canvas.FillRect({ -.58f, y, 1.16f, .013f }, Color{ 255, 155, 94, 61 });
  }
  canvas.PopClip();
  canvas.PopTransform();
}

inline void Valley(Renderer &canvas) {
  Random random;
  Mountains(canvas, random);
  const Color far{ 158, 65, 87 }, sandstone{ 245, 128, 85 };
  Butte(canvas, { 405, 475 }, 83, 106, far, sandstone);
  Butte(canvas, { 460, 475 }, 42, 84, far, sandstone);
  Butte(canvas, { 863, 471 }, 118, 89, far, sandstone);
  Butte(canvas, { 912, 471 }, 72, 124, far, sandstone);

  // The river is a reflective gradient clipped to a winding Bézier contour.
  canvas.FillRect({ 0, 466, 1280, 254 },
                  LinearGradient{ { 0, 466 }, { 0, 700 }, { 239, 124, 78 }, { 116, 46, 85 } });
  for (int i = 0; i < 145; ++i) {
    const auto x = random.Between(160, 1120), y = random.Between(472, 662);
    const auto length = random.Between(6, 95);
    canvas.FillEllipse({ x, y }, { length, random.Between(.42f, 1.56f) }, Color{ 97, 40, 77, 47 });
  }
  for (int i = 0; i < 35; ++i) {
    const float x = random.Between(293, 984), y = random.Between(470, 560);
    const float size = (y - 453) * random.Between(.055f, .29f);
    canvas.FillEllipse({ x + (x - 640) * .05f, y }, { size * 2.8f, size * .14f }, Color{ 102, 39, 78, 84 });
    canvas.FillTriangle({ x - size, y }, { x, y - size * .62f }, { x + size * .72f, y },
                        Color{ 139, 55, 79, 153 });
    canvas.FillTriangle({ x, y }, { x, y - size * .62f }, { x + (x < 640 ? .72f : -1.f) * size, y },
                        Color{ 255, 171, 83, 163 });
  }
  Path river{ { 670, 466 } };
  river.CubicTo({ 331, 487 }, { 939, 494 }, { 615, 523 }, 17)
      .CubicTo({ 60, 574 }, { 1000, 605 }, { 243, 720 }, 22)
      .LineTo({ 845, 720 })
      .CubicTo({ 997, 599 }, { 223, 564 }, { 665, 532 }, 22)
      .CubicTo({ 994, 502 }, { 402, 490 }, { 722, 466 }, 17);
  canvas.FillPolygon(river.Points(),
                     LinearGradient{ { 0, 466 }, { 0, 720 }, { 255, 233, 142 }, { 171, 106, 175 } });
  canvas.PushClipPath(river.Points());
  for (int i = 0; i < 155; ++i) {
    const float y = random.Between(468, 710);
    canvas.FillRect({ random.Between(344, 837), y, random.Between(7, 86), random.Between(1, 3) },
                    Color{ 255, 238, 171, 158 });
  }
  canvas.PopClip();
  canvas.Stroke(river.Points(), { .width = 2, .join = StrokeJoin::Round }, Color{ 255, 187, 102 });
  const Color red{ 99, 40, 78 };
  Butte(canvas, { 209, 533 }, 256, 169, red, sandstone);
  Butte(canvas, { 99, 529 }, 144, 226, red, sandstone);
  Butte(canvas, { 1008, 527 }, 144, 173, red, sandstone);
  Butte(canvas, { 1126, 540 }, 215, 260, red, sandstone);

  // Alternating sand banks. Give each crest a thin highlight, then hatch
  // the slip face with progressively shorter curves.
  const auto bank = [&](bool east, float x, float y, float rise, Color face) {
    canvas.PushTransform(Transform2D::Translation({ east ? 1280.f : 0.f, y }) *
                         Transform2D::Scaling({ east ? -1.f : 1.f, 1 }));
    Path crest{ { -1, -rise } };
    crest.CubicTo({ x * .26f, -rise * 1.12f }, { x * .66f, -rise * .19f }, { x, 0 }, 17);
    Path slope = crest;
    slope.CubicTo({ x * .8f, 4 }, { x * .52f, 23 }, { 0, 63 }, 14);
    canvas.FillPolygon(slope.Points(), LinearGradient{ { 0, -rise }, { 0, 46 }, face, Mix(face, Ink, .52f) });
    canvas.Stroke(crest.Points(), { .width = 2.2f }, Color{ 255, 177, 91, 207 });
    for (float i : { 1.f, 2.f, 3.f, 6.f }) {
      canvas.DrawBezier({ 0, -rise + i * 7 }, { x * .23f, -rise + i * 6 }, { x * .45f, -rise * .34f + i * 5 },
                        { x * (.88f - i * .06f), 1 + i * 1.4f }, 1.3f, Color{ 255, 146, 113, 51 }, 10);
    }
    canvas.PopTransform();
  };
  bank(false, 422, 523, 64, { 198, 71, 66 });
  bank(true, 451, 536, 44, { 201, 74, 83 });
  bank(false, 315, 574, 83, { 136, 49, 79 });
  bank(true, 326, 586, 92, { 148, 48, 77 });
  bank(false, 497, 622, 69, { 117, 44, 80 });
  bank(true, 523, 610, 56, { 108, 40, 77 });
  bank(false, 318, 666, 68, { 74, 32, 71 });
  bank(true, 361, 665, 72, { 77, 32, 70 });
}

// A small settlement cut into the eastern rim, with a pair of tall radio masts.
inline void Rim(Renderer &canvas) {
  constexpr Color shadow{ 39, 25, 61 };
  const auto tower = [&](float x, float y, float width) {
    canvas.FillRect({ x - width / 2, y, width, 610 - y }, shadow);
    canvas.FillCircle({ x, y }, width / 2, shadow);
    canvas.FillRect({ x - width / 2, y, 2, 550 - y }, Color{ 237, 114, 75 });
    canvas.FillRect({ x - width * .6f, y + 9, width * 1.2f, 4 }, Ink);
    canvas.DrawLine({ x, y }, { x, y - width }, 2, shadow);
    for (int dy = 16; y + dy < 572; dy += 12) {
      const float row = y + dy;
      canvas.FillRect({ x - 3, row, 2, 5 }, Cream);
      canvas.FillRect({ x + 3, row, 2, 5 }, Color{ 243, 128, 83 });
    }
  };
  tower(1071, 494, 21);
  tower(1102, 459, 35);
  tower(1142, 489, 30);
  tower(1172, 477, 20);
  for (float x : { 1132.f, 1189.f }) {
    const auto top = x == 1132 ? 392.f : 412.f;
    canvas.FillTriangle({ x - 5, 550 }, { x, top }, { x + 5, 550 }, shadow);
    canvas.FillCircle({ x, top }, 2, Cream);
    canvas.DrawLine({ x - 8, top + 32 }, { x + 8, top + 32 }, 3, shadow);
  }
  canvas.DrawBezier({ 1132, 424 }, { 1148, 460 }, { 1177, 461 }, { 1189, 444 }, 1.4f, shadow, 14);
  constexpr std::array right{ Vector2f{ 690, 765 },  Vector2f{ 827, 668 },  Vector2f{ 960, 627 },
                              Vector2f{ 971, 589 },  Vector2f{ 1008, 580 }, Vector2f{ 1017, 549 },
                              Vector2f{ 1116, 525 }, Vector2f{ 1221, 455 }, Vector2f{ 1340, 416 },
                              Vector2f{ 1340, 765 } };
  constexpr std::array left{ Vector2f{ -60, 502 }, Vector2f{ 80, 553 },  Vector2f{ 114, 608 },
                             Vector2f{ 178, 616 }, Vector2f{ 221, 666 }, Vector2f{ 302, 679 },
                             Vector2f{ 410, 720 }, Vector2f{ 537, 765 }, Vector2f{ -60, 765 } };
  for (auto edge : { std::span<const Vector2f>{ left }, std::span<const Vector2f>{ right } }) {
    canvas.FillPolygon(edge, LinearGradient{ { 0, 510 }, { 0, 720 }, { 67, 33, 72 }, { 18, 19, 45 } });
    canvas.Stroke(edge, { .width = 2.5f }, Color{ 244, 115, 77 });
  }
  Random random;
  for (int i = 0; i < 95; ++i) {
    const auto x = random.Between(965, 1330), y = random.Between(545, 700);
    if (y > 606 - (x - 970) * .28f) {
      canvas.FillRect({ x, y, random.Between(2, 8), 2 }, Color{ 255, 156, 79, 181 });
    }
  }
  for (int side : { 0, 1 }) {
    canvas.PushTransform(Transform2D::Translation({ 1280.f * side, side ? -48.f : 0.f }) *
                         Transform2D::Scaling({ side ? -1.f : 1.f, 1 }));
    Path rocks{ { -60, 830 } };
    constexpr Color night{ 16, 16, 41 };
    for (int i = -4; i <= 31; ++i) {
      const auto x = 16.f * i, y = 566 + .46f * x + random.Between(-12, 12);
      rocks.LineTo({ x, y }).LineTo({ x + 7, y - 2 });
      if (i % 5 == side || i == 3) {
        const auto size = random.Between(26, 73);
        for (int leaf = -4; leaf <= 4; ++leaf) {
          const auto angle = .31f * leaf, length = size * random.Between(.51f, 1.2f);
          canvas.FillTriangle({ x - 5, y + 9 }, { x + 5, y + 9 },
                              { x + length * std::sin(angle), y - length * std::cos(angle) }, night);
        }
      }
    }
    rocks.LineTo({ 524, 830 });
    canvas.FillPolygon(rocks.Points(), night);
    canvas.PopTransform();
  }
}

// Paint at twice the nominal size. Mip selection keeps the rigging legible when
// the user zooms, without re-tessellating or rebuilding the hull each frame.
inline Texture Airship(Renderer &canvas) {
  auto ship = Layer(canvas, { 608, 400 }, [&] {
    canvas.PushTransform(Transform2D::Translation({ 304, 168 }) * Transform2D::Scaling({ 2, 2 }));
    constexpr Color gold{ 255, 190, 81 }, rust{ 164, 40, 42 };
    for (float sign : { -1.f, 1.f }) {
      canvas.PushTransform(Transform2D::Scaling({ 1, sign }));
      constexpr std::array fin{ Vector2f{ -89, 11 }, Vector2f{ -139, 55 }, Vector2f{ -114, 54 },
                                Vector2f{ -38, 21 } };
      canvas.FillPolygon(fin, rust);
      canvas.Stroke(fin, { .width = 2, .closed = true }, Ink);
      canvas.DrawLine({ -121, 44 }, { -74, 26 }, 3, gold);
      canvas.PopTransform();
    }
    for (float x : { -87.f, -55.f, -8.f, 42.f, 88.f }) {
      canvas.DrawLine({ x, 20 }, { x * .49f, 80 }, 1.8f, Ink);
    }

    Path fabric{ { -127, 0 } };
    fabric.CubicTo({ -56, -82 }, { 130, -78 }, { 137, -4 }, 24)
        .CubicTo({ 136, 60 }, { -37, 83 }, { -127, 0 }, 24);
    canvas.FillPolygon(fabric.Points(),
                       LinearGradient{ { 0, -60 }, { 0, 57 }, { 255, 114, 55 }, { 116, 17, 58 } });
    canvas.PushClipPath(fabric.Points());
    for (float x : { -114.f, -60.f, 8.f, 76.f, 129.f }) {
      const auto bend = x * .25f - 6;
      Path panel{ { x, -60 } };
      panel.CubicTo({ x + bend, -22 }, { x + bend, 25 }, { x, 60 }, 12)
          .LineTo({ x + 22, 60 })
          .CubicTo({ x + bend + 29, 22 }, { x + bend + 29, -26 }, { x + 22, -60 }, 12);
      canvas.FillPolygon(panel.Points(),
                         LinearGradient{ { 0, -55 }, { 0, 51 }, { 255, 246, 186 }, { 238, 141, 80 } });
    }
    for (float y : { -31.f, 0.f, 31.f }) {
      Path piping{ { -127, 0 } };
      piping.CubicTo({ -70, y * 1.5f }, { 95, y * 1.46f }, { 137, -4 }, 20);
      canvas.Stroke(piping.Points(), { .width = 1.3f }, Color{ 96, 27, 55, 169 });
    }
    canvas.SetBlendMode(BlendMode::Multiply);
    canvas.FillEllipse({ -12, 73 }, { 162, 68 }, Color{ 104, 51, 114, 163 });
    canvas.SetBlendMode(BlendMode::Screen);
    canvas.FillEllipse({ 33, -32 }, { 75, 12 }, Color{ 255, 184, 94, 103 });
    canvas.SetBlendMode(BlendMode::SourceOver);
    canvas.PopClip();
    canvas.Stroke(fabric.Points(), { .width = 2.5f, .closed = true }, Ink);
    canvas.FillCircle({ -12, -1 }, 19, Ink);
    canvas.FillCircle({ -12, -1 }, 16, gold);
    canvas.FillCircle({ -12, -1 }, 14, Ink);
    Star(canvas, { -12, -1 }, 12);
    canvas.FillCircle({ 137, -4 }, 5, gold);

    constexpr std::array hull{ Vector2f{ -58, 74 }, Vector2f{ 69, 74 }, Vector2f{ 34, 96 },
                               Vector2f{ -30, 96 } };
    canvas.FillPolygon(hull, Ink);
    canvas.FillRect({ -37, 63, 81, 15 }, Ink, 5);
    canvas.DrawLine({ -57, 75 }, { 67, 75 }, 2, gold);
    for (int i = -3; i <= 3; ++i) {
      const float x = 10.f * i;
      canvas.FillRect({ x, 66, 6, 6 }, Cream, 1);
      canvas.FillCircle({ x, 84 }, 2.3f, gold);
    }
    canvas.FillRect({ -73, 77, 34, 8 }, Ink, 3);
    canvas.PopTransform();
  });
  Require(canvas.GenerateMipmaps(ship));
  return ship;
}

inline Texture Landscape(Renderer &canvas) {
  auto planet = Planet(canvas);
  auto rings = Rings(canvas);
  Image paper{ { 137, 137 } };
  Random random;
  for (auto &pixel : paper.Pixels()) {
    const auto value = static_cast<std::uint8_t>(random.Between(0, 256));
    pixel = { value, value, value, 14 };
  }
  const auto grain = Require(canvas.CreateTexture(paper));
  return Layer(canvas, Frame, [&] {
    Sky(canvas, planet, rings);
    Valley(canvas);
    canvas.SetBlendMode(BlendMode::Overlay);
    canvas.Draw(Sprite{ .texture = grain,
                        .scale = { 1280.f / 137, 720.f / 137 },
                        .addressX = TextureAddress::Repeat,
                        .addressY = TextureAddress::Repeat,
                        .sampleRect = Rectf{ 0, 0, 1280, 720 } });
  });
}
} // namespace showcase
