# Error · Dune Core

[API index](../README.md) · [Core guide](../../Modules/Core.md) · [Core/Settings example](../../../Examples/Core/Settings.cpp)

Link `Dune::Core` and include [`<Dune/Core/Error.hpp>`](../../../Include/Dune/Core/Error.hpp). Values own their storage unless marked as views. Synchronize shared mutation. File and path operations are synchronous and need no display.

## ErrorCode

```cpp
enum class ErrorCode
```

Category of a recoverable failure. See Error for operation-specific details.

| Enumerator | Contract |
| --- | --- |
| `InvalidArgument` | Input violates a documented constraint. |
| `Unsupported` | Requested feature or format is unavailable. |
| `Io` | Failed to read or write data. |
| `InvalidData` | Malformed or truncated asset. |
| `LimitExceeded` | Configured resource limit would be exceeded. |
| `inline constexpr std::string_view Platform` | Failure in a native API. |
| `InvalidState` | Operation is unavailable in the current state. |
| `DeviceLost` | Hardware connection was lost. |

## Error

```cpp
class Error
```

Owned diagnostic returned through std::expected. Safe to retain after resource destruction.

| Member | Contract |
| --- | --- |
| `Error(ErrorCode code, std::string message)` | Save a category and contextual UTF-8 message. |
| `ErrorCode Code() const noexcept` | Machine-readable condition. |
| `const std::string &Message() const noexcept` | Description valid until this object is moved from or destroyed. |
