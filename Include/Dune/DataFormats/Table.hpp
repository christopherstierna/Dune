#pragma once

#include <cstddef>
#include <expected>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <Dune/Core/File.hpp>
#include <Dune/DataFormats/Export.hpp>

namespace dune {
/// @addtogroup DataFormats
/// @{

/// Both delimiters use double quotes and escape embedded quotes by doubling.
enum class Delimiter {
  Comma, ///< CSV with comma-separated fields.
  Tab    ///< TSV with horizontal tabs between fields.
};
/// Decoded UTF-8 fields. Even numbers and empty cells are strings.
using TableRow = std::vector<std::string>;

/// An owned table. Use TableReader and WriteRow to process a row at a time instead.
struct Table {
  std::optional<TableRow> header; ///< Optional first record, excluded from rows.
  std::vector<TableRow> rows;     ///< Data records.
  /// Compare the optional header and all ordered fields and records.
  bool operator==(const Table &) const = default;
};

/// Bounds for both reading and writing. Counts and byte limits are inclusive.
struct TableOptions {
  Delimiter delimiter{ Delimiter::Comma }; ///< CSV or TSV.
  bool header{};                           ///< Require a header when parsing. WriteTable uses Table::header.
  bool allowUnevenRows{};                  ///< Otherwise require the width of the first record.
  std::size_t fieldBytes{ 1024 * 1024 };   ///< Decoded size per field.
  std::size_t recordBytes{ 4 * 1024 * 1024 }; ///< Encoded size excluding line terminator.
  std::size_t columns{ 4096 };                ///< Fields per record.
  std::size_t bytes{ 64 * 1024 * 1024 };      ///< Entire encoded table including line endings.
  std::size_t records{ 1024 * 1024 };         ///< Includes any header.
  std::size_t fields{ 4 * 1024 * 1024 };      ///< Total fields, including empty cells and header.
};

/// True if the CSV/TSV codec is compiled in. Otherwise operations report Unsupported.
[[nodiscard]] DUNE_DATA_FORMATS_API bool SupportsTables() noexcept;

/// A synchronous record callback. Receives ownership, plus true only for the header.
/// Do not reenter the reader. Callback exceptions propagate.
using TableSink = std::function<void(TableRow row, bool header)>;

/// Single-stream incremental reader. Split at any byte, even inside UTF-8 or an
/// escaped quote. Earlier records stay delivered after a later error. Discard on failure.
class DUNE_DATA_FORMATS_API TableReader {
public:
  /// Begin a new table with the given cumulative and per-record limits.
  explicit TableReader(TableOptions options = {});
  /// Consume a chunk. No input or callback is retained. Diagnostics identify
  /// the one-based record and field.
  [[nodiscard]] std::expected<void, Error> Feed(std::string_view chunk, const TableSink &sink);
  /// End input and deliver the last unterminated record. Required once per table.
  [[nodiscard]] std::expected<void, Error> Finish(const TableSink &sink);

private:
  enum class State { Start, Bare, Quoted, Closing, Done };
  void Field();
  void Record(const TableSink &sink);
  [[noreturn]] void Fail(ErrorCode code, std::string_view message) const;
  TableOptions options;
  TableRow row;
  std::string cell;
  std::size_t bytes{}, records{}, recordBytes{}, width{};
  State state{};
  bool afterCr{};
};

/// Serialize one nonempty row, including CRLF. Each call checks limits independently.
[[nodiscard]] DUNE_DATA_FORMATS_API std::expected<std::string, Error> WriteRow(const TableRow &row,
                                                                               TableOptions options = {});

/// Decode a complete UTF-8 table, accepting LF, CRLF or CR record endings.
[[nodiscard]] DUNE_DATA_FORMATS_API std::expected<Table, Error> ParseTable(std::string_view text,
                                                                           TableOptions options = {});

/// Write all records including any Table::header, ending each with CRLF.
[[nodiscard]] DUNE_DATA_FORMATS_API std::expected<std::string, Error> WriteTable(const Table &table,
                                                                                 TableOptions options = {});

/// Use bounded ReadBytes and ParseTable. Use TableReader for larger streams.
[[nodiscard]] DUNE_DATA_FORMATS_API std::expected<Table, Error> LoadTable(const std::filesystem::path &path,
                                                                          TableOptions options = {});

/// Encode before replacing the destination with WriteText.
[[nodiscard]] DUNE_DATA_FORMATS_API std::expected<void, Error> SaveTable(const std::filesystem::path &path,
                                                                         const Table &table,
                                                                         TableOptions options = {},
                                                                         WriteMode mode = WriteMode::Atomic);
/// @}
} // namespace dune
