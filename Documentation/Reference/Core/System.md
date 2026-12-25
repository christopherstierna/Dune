# System · Dune Core

[API index](../README.md) · [Core guide](../../Modules/Core.md) · [Window/SystemInfo example](../../../Examples/Window/SystemInfo.cpp)

Link `Dune::Core` and include [`<Dune/Core/System.hpp>`](../../../Include/Dune/Core/System.hpp). Values own their storage unless marked as views. Synchronize shared mutation. File and path operations are synchronous and need no display.

## ApplicationFolder

```cpp
enum class ApplicationFolder
```

Per-application storage classes. Pass a single portable identifier to ApplicationDirectory.

| Enumerator | Contract |
| --- | --- |
| `Configuration` | User preferences and other settings. |
| `Data` | Persistent application data. |
| `Cache` | Regenerable content. |
| `State` | Local history, logs and other persistent session state. |

## SystemLocation

```cpp
enum class SystemLocation
```

Application-independent user and process locations.

| Enumerator | Contract |
| --- | --- |
| `Temporary` | Temporary directory selected by the system. |
| `Home` | Current user's home. |
| `Documents` | User documents, honoring redirection where supported. |
| `Downloads` | User downloads, honoring redirection where supported. |
| `Executable` | Full path to the running executable file. |
| `Resources` | Bundle resources on macOS, otherwise the executable's directory. |

## ApplicationDirectory

```cpp
std::expected<std::filesystem::path, Error> ApplicationDirectory(ApplicationFolder folder, std::string_view identifier)
```

Return an absolute path without creating directories. The leaf need not exist. identifier must be a nonempty UTF-8 path component of at most 255 bytes without control characters, Windows reserved names or punctuation, trailing spaces or dots. Invalid arguments return InvalidArgument. An unresolved location returns Platform and an inaccessible path or non-directory returns Io.

## SystemPath

```cpp
std::expected<std::filesystem::path, Error> SystemPath(SystemLocation location)
```

Resolve a location without creating it. User folders may be absent. Unknown locations return InvalidArgument. Missing system information returns Platform. Inaccessible paths return Io. Synchronize environment changes with all path lookups. Each result owns its native path.

## SystemInfo

```cpp
struct SystemInfo
```

Owned host snapshot. Missing strings are empty and an unknown processor count is zero.

| Member | Contract |
| --- | --- |
| `std::string osName` | OS family, e.g. macOS. |
| `std::string osVersion` | OS release, or kernel release on Linux. |
| `std::string architecture` | Native machine architecture reported by the OS. |
| `unsigned logicalProcessors{}` | Hardware concurrency hint for this process. |

## GetSystemInfo

```cpp
SystemInfo GetSystemInfo()
```

Query the running host on any thread without initializing a window, graphics or audio device.
