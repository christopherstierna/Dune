# Flags · Dune Core

[API index](../README.md) · [Core guide](../../Modules/Core.md) · [Input/Shortcuts example](../../../Examples/Input/Shortcuts.cpp)

Link `Dune::Core` and include [`<Dune/Core/Flags.hpp>`](../../../Include/Dune/Core/Flags.hpp). Values own their storage unless marked as views. Synchronize shared mutation. File and path operations are synchronous and need no display.

## Flags

```cpp
template <class E> requires std::is_scoped_enum_v<E> class Flags
```

Type-safe set for scoped enumerators whose underlying values are bit masks.

| Member | Contract |
| --- | --- |
| `constexpr Flags() noexcept = default` | The empty set. |
| `constexpr Flags(E value) noexcept` | Start with a single flag or a combination declared by the enum. |
| `constexpr bool Contains(Flags flags) const noexcept` | True if every requested bit is set. The empty set is always contained. |
| `constexpr Flags &Set(Flags flags, bool enabled = true) noexcept` | Add or remove all specified bits. |
| `constexpr Flags operator\|(Flags other) const noexcept` | Return the union without changing either set. |
| `explicit constexpr operator bool() const noexcept` | Return true if at least one bit is set. |
| `constexpr bool operator==(const Flags &) const noexcept = default` | Exact mask comparison. |
