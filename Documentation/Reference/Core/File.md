# File · Dune Core

[API index](../README.md) · [Core guide](../../Modules/Core.md) · [Core/Settings example](../../../Examples/Core/Settings.cpp)

Link `Dune::Core` and include [`<Dune/Core/File.hpp>`](../../../Include/Dune/Core/File.hpp). Values own their storage unless marked as views. Synchronize shared mutation. File and path operations are synchronous and need no display.

## WriteMode

```cpp
enum class WriteMode
```

How to publish a synchronous file write.

| Enumerator | Contract |
| --- | --- |
| `Direct` | Truncate or create. An I/O error can leave a partial file. |
| `Atomic` | Close a new sibling before replacing the destination in one rename. No direct-write fallback. |

## ReadBytes

```cpp
std::expected<std::vector<std::byte>, Error> ReadBytes(const std::filesystem::path &path, std::size_t maxBytes = 64 * 1024 * 1024)
```

Read a file into owned bytes, checking maxBytes before allocation and during input. Empty or NUL-containing paths return InvalidArgument. Read failures return Io and excess data returns LimitExceeded. All file operations are synchronous. Synchronize concurrent changes to the same path.

## ReadText

```cpp
std::expected<std::string, Error> ReadText(const std::filesystem::path &path, std::size_t maxBytes = 64 * 1024 * 1024)
```

Read UTF-8 bytes without newline or BOM conversion. Same limits and path rules as ReadBytes. Embedded U+0000 is valid. Malformed input returns InvalidData.

## WriteBytes

```cpp
std::expected<void, Error> WriteBytes(const std::filesystem::path &path, std::span<const std::byte> bytes, WriteMode mode = WriteMode::Direct)
```

Write the borrowed bytes as-is without creating parent directories. Same path rules as ReadBytes. Atomic mode replaces a directory entry, including a symlink, without guaranteeing power-loss durability. A failed replacement returns Io and leaves the previous file intact. Unknown modes return InvalidArgument.

## WriteText

```cpp
std::expected<void, Error> WriteText(const std::filesystem::path &path, std::string_view text, WriteMode mode = WriteMode::Direct)
```

Validate borrowed UTF-8 before opening the file. InvalidData leaves it untouched. No newline or BOM conversion. Otherwise follows WriteBytes.
