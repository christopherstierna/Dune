# Version · Dune Core

[API index](../README.md) · [Core guide](../../Modules/Core.md) · [Animation/Keyframes example](../../../Examples/Animation/Keyframes.cpp)

Link `Dune::Core` and include [`<Dune/Core/Version.hpp>`](../../../CMake/Version.hpp.in). Values own their storage unless marked as views. Synchronize shared mutation. File and path operations are synchronous and need no display.

## VersionMajor

```cpp
inline constexpr int VersionMajor = 1
```

Major version, incremented for incompatible API changes.

## VersionMinor

```cpp
inline constexpr int VersionMinor = 4
```

Minor release, incremented for compatible additions.

## VersionPatch

```cpp
inline constexpr int VersionPatch = 0
```

Patch release.

## Version

```cpp
inline constexpr std::string_view Version = "1.4.0"
```

Semantic version of the headers being compiled.

## Platform

```cpp
inline constexpr std::string_view Platform
```

Operating system selected by the build toolchain.
