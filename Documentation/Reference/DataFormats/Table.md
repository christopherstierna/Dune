# Table · Dune DataFormats

[API index](../README.md) · [DataFormats guide](../../Modules/DataFormats.md) · [DataFormats/Settings example](../../../Examples/DataFormats/Settings.cpp)

Link `Dune::DataFormats` and include [`<Dune/DataFormats/Table.hpp>`](../../../Include/Dune/DataFormats/Table.hpp). Input is borrowed for the call. Returned documents, rows and strings own their contents. An omitted codec returns `ErrorCode::Unsupported`. File operations use Core and need no window.

## Delimiter

```cpp
enum class Delimiter
```

Both delimiters use double quotes and escape embedded quotes by doubling.

| Enumerator | Contract |
| --- | --- |
| `Comma` | CSV with comma-separated fields. |
| `Tab` | TSV with horizontal tabs between fields. |

## TableRow

```cpp
using TableRow = std::vector<std::string>
```

Decoded UTF-8 fields. Even numbers and empty cells are strings.

## Table

```cpp
struct Table
```

An owned table. Use TableReader and WriteRow to process a row at a time instead.

| Member | Contract |
| --- | --- |
| `std::optional<TableRow> header` | Optional first record, excluded from rows. |
| `std::vector<TableRow> rows` | Data records. |
| `bool operator==(const Table &) const = default` | Compare the optional header and all ordered fields and records. |

## TableOptions

```cpp
struct TableOptions
```

Bounds for both reading and writing. Counts and byte limits are inclusive.

| Member | Contract |
| --- | --- |
| `Delimiter delimiter{ Delimiter::Comma }` | CSV or TSV. |
| `bool header{}` | Require a header when parsing. WriteTable uses Table::header. |
| `bool allowUnevenRows{}` | Otherwise require the width of the first record. |
| `std::size_t fieldBytes{ 1024 * 1024 }` | Decoded size per field. |
| `std::size_t recordBytes{ 4 * 1024 * 1024 }` | Encoded size excluding line terminator. |
| `std::size_t columns{ 4096 }` | Fields per record. |
| `std::size_t bytes{ 64 * 1024 * 1024 }` | Entire encoded table including line endings. |
| `std::size_t records{ 1024 * 1024 }` | Includes any header. |
| `std::size_t fields{ 4 * 1024 * 1024 }` | Total fields, including empty cells and header. |

## SupportsTables

```cpp
bool SupportsTables() noexcept
```

True if the CSV/TSV codec is compiled in. Otherwise operations report Unsupported.

## TableSink

```cpp
using TableSink = std::function<void(TableRow row, bool header)>
```

A synchronous record callback. Receives ownership, plus true only for the header. Do not reenter the reader. Callback exceptions propagate.

## TableReader

Use the same reader for successive chunks. Call `Finish` once after the last byte. The [table tests](../../../Tests/DataFormats.cpp) demonstrate splits inside fields.

```cpp
class TableReader
```

Single-stream incremental reader. Split at any byte, even inside UTF-8 or an escaped quote. Earlier records stay delivered after a later error. Discard on failure.

| Member | Contract |
| --- | --- |
| `explicit TableReader(TableOptions options = {})` | Begin a new table with the given cumulative and per-record limits. |
| `std::expected<void, Error> Feed(std::string_view chunk, const TableSink &sink)` | Consume a chunk. No input or callback is retained. Diagnostics identify the one-based record and field. |
| `std::expected<void, Error> Finish(const TableSink &sink)` | End input and deliver the last unterminated record. Required once per table. |

## WriteRow

```cpp
std::expected<std::string, Error> WriteRow(const TableRow &row, TableOptions options = {})
```

Serialize one nonempty row, including CRLF. Each call checks limits independently.

## ParseTable

```cpp
std::expected<Table, Error> ParseTable(std::string_view text, TableOptions options = {})
```

Decode a complete UTF-8 table, accepting LF, CRLF or CR record endings.

## WriteTable

```cpp
std::expected<std::string, Error> WriteTable(const Table &table, TableOptions options = {})
```

Write all records including any Table::header, ending each with CRLF.

## LoadTable

```cpp
std::expected<Table, Error> LoadTable(const std::filesystem::path &path, TableOptions options = {})
```

Use bounded ReadBytes and ParseTable. Use TableReader for larger streams.

## SaveTable

```cpp
std::expected<void, Error> SaveTable(const std::filesystem::path &path, const Table &table, TableOptions options = {}, WriteMode mode = WriteMode::Atomic)
```

Encode before replacing the destination with WriteText.
