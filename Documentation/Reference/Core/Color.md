# Color · Dune Core

[API index](../README.md) · [Values guide](../../Modules/Values.md) · [Renderer/Window example](../../../Examples/Renderer/Window.cpp)

Link `Dune::Core` and include [`<Dune/Core/Color.hpp>`](../../../Include/Dune/Core/Color.hpp). Values own their storage unless marked as views. Synchronize shared mutation. File and path operations are synchronous and need no display.

## Color

```cpp
struct Color
```

Straight-alpha color with sRGB-encoded byte channels. Default is opaque black.

| Member | Contract |
| --- | --- |
| `std::uint8_t r{}` | Encoded red. |
| `std::uint8_t g{}` | Encoded green. |
| `std::uint8_t b{}` | Encoded blue. |
| `std::uint8_t a{ 255 }` | Linear opacity. |
| `static const Color Black` | Opaque black. |
| `static const Color White` | Opaque white. |
| `static const Color Transparent` | Transparent black. |
| `static const Color Red` | Opaque red. |
| `static const Color Green` | Opaque green. |
| `static const Color Blue` | Opaque blue. |
| `constexpr std::uint32_t ToRGBA() const noexcept` | Numeric 0xRRGGBBAA, independent of host byte order. |
| `static constexpr Color FromRGBA(std::uint32_t value) noexcept` | Extract bytes from numeric 0xRRGGBBAA. |
| `constexpr bool operator==(const Color &) const = default` | Exact channel comparison. |

## LinearColor

```cpp
struct LinearColor
```

Straight-alpha color in linear sRGB primaries, nominally [0,1] per component.

| Member | Contract |
| --- | --- |
| `float r{}` | Linear red. |
| `float g{}` | Linear green. |
| `float b{}` | Linear blue. |
| `float a{ 1 }` | Linear opacity. |

## ToLinear

```cpp
inline LinearColor ToLinear(Color color) noexcept
```

Decode the sRGB transfer curve. Alpha is scaled without gamma correction.

## ToSRGB

```cpp
inline Color ToSRGB(LinearColor color) noexcept
```

Encode linear RGB as sRGB. Saturate to the byte range, map NaN to zero and round to nearest.
