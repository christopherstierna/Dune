# Document · Dune DataFormats

[API index](../README.md) · [DataFormats guide](../../Modules/DataFormats.md) · [DataFormats/Settings example](../../../Examples/DataFormats/Settings.cpp)

Link `Dune::DataFormats` and include [`<Dune/DataFormats/Document.hpp>`](../../../Include/Dune/DataFormats/Document.hpp). Input is borrowed for the call. Returned documents, rows and strings own their contents. An omitted codec returns `ErrorCode::Unsupported`. File operations use Core and need no window.

## DocumentFormat

```cpp
enum class DocumentFormat
```

Select syntax explicitly, independently of any file extension.

| Enumerator | Contract |
| --- | --- |
| `Json` | A single JSON value with finite numbers and unique keys. |
| `Yaml` | One configuration document. Tags, anchors and aliases are unsupported. |
| `Toml` | A root table with typed local and offset dates and times. |

## DateTimeKind

```cpp
enum class DateTimeKind
```

TOML distinguishes local values from instants carrying an explicit UTC offset.

| Enumerator | Contract |
| --- | --- |
| `Date` | Calendar date without a time. |
| `Time` | Local time with optional fractional seconds. |
| `LocalDateTime` | Calendar date and time without an offset. |
| `OffsetDateTime` | Calendar date and time with Z or a signed UTC offset. |

## DocumentDateTime

```cpp
struct DocumentDateTime
```

A validated TOML date/time literal. Fractional seconds and offsets retain their spelling.

| Member | Contract |
| --- | --- |
| `DateTimeKind kind{}` | Temporal type. |
| `std::string text` | Literal without quotes. Checked again on write. |
| `bool operator==(const DocumentDateTime &) const = default` | Compare both temporal kind and literal spelling. |

## Document

```cpp
struct Document
```

Owned tree. Copying is deep. Edit using std::get on value, for example std::get&lt;Document::Object&gt;(doc.value).at("size").value = 12.5. Synchronize concurrent mutation. Object keys are case-sensitive and sorted by byte.

| Member | Contract |
| --- | --- |
| `using Array = std::vector<Document>` | Ordered sequence. |
| `using Object = std::map<std::string, Document, std::less<>>` | Unique UTF-8 keys. |
| `std::variant<std::nullptr_t, bool, std::int64_t, double, std::string, DocumentDateTime, Array, Object> value{ nullptr }` | Null, boolean, signed integer, floating point, UTF-8 string, TOML date/time or container. |
| `bool operator==(const Document &) const = default` | Compare types and values recursively. IEEE NaN values compare unequal. |

## DocumentLimits

```cpp
struct DocumentLimits
```

Bounds applied independently to input and output. Root counts as one value at depth zero.

| Member | Contract |
| --- | --- |
| `std::size_t bytes{ 16 * 1024 * 1024 }` | Maximum encoded bytes. |
| `std::size_t depth{ 64 }` | Maximum child depth, capped at 128 even if raised. |
| `std::size_t values{ 256 * 1024 }` | Includes containers but not object keys. |

## SupportsDocument

```cpp
bool SupportsDocument(DocumentFormat format) noexcept
```

Return true if the given codec is compiled in. Unavailable codecs report Unsupported.

## ParseDocument

```cpp
std::expected<Document, Error> ParseDocument(DocumentFormat format, std::string_view text, DocumentLimits limits = {})
```

Parse UTF-8 without borrowing input. Reject duplicate keys. InvalidData syntax diagnostics include a one-based line and byte column. Limits return LimitExceeded.

## WriteDocument

```cpp
std::expected<std::string, Error> WriteDocument(DocumentFormat format, const Document &document, unsigned indent = 2, DocumentLimits limits = {})
```

Serialize an owned tree. JSON uses spaces per level (zero for compact output, maximum eight). YAML and TOML use fixed formatting. Unrepresentable values fail.

## LoadDocument

```cpp
std::expected<Document, Error> LoadDocument(DocumentFormat format, const std::filesystem::path &path, DocumentLimits limits = {})
```

Bounded ReadBytes followed by ParseDocument. No application or window is needed.

## SaveDocument

```cpp
std::expected<void, Error> SaveDocument(DocumentFormat format, const std::filesystem::path &path, const Document &document, WriteMode mode = WriteMode::Atomic, unsigned indent = 2, DocumentLimits limits = {})
```

Encode before touching the destination, then WriteText. Atomic replacement is the default. Rewrites omit comments and original formatting.
