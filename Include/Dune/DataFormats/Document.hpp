#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include <Dune/Core/File.hpp>
#include <Dune/DataFormats/Export.hpp>

namespace dune {
/// @addtogroup DataFormats
/// @{

/// Select syntax explicitly, independently of any file extension.
enum class DocumentFormat {
  Json, ///< A single JSON value with finite numbers and unique keys.
  Yaml, ///< One configuration document. Tags, anchors and aliases are unsupported.
  Toml  ///< A root table with typed local and offset dates and times.
};

/// TOML distinguishes local values from instants carrying an explicit UTC offset.
enum class DateTimeKind {
  Date,          ///< Calendar date without a time.
  Time,          ///< Local time with optional fractional seconds.
  LocalDateTime, ///< Calendar date and time without an offset.
  OffsetDateTime ///< Calendar date and time with Z or a signed UTC offset.
};

/// A validated TOML date/time literal. Fractional seconds and offsets retain their spelling.
struct DocumentDateTime {
  DateTimeKind kind{}; ///< Temporal type.
  std::string text;    ///< Literal without quotes. Checked again on write.
  /// Compare both temporal kind and literal spelling.
  bool operator==(const DocumentDateTime &) const = default;
};

/// Owned tree. Copying is deep. Edit using std::get on value, for example
/// std::get<Document::Object>(doc.value).at("size").value = 12.5.
/// Synchronize concurrent mutation. Object keys are case-sensitive and sorted by byte.
struct Document {
  using Array = std::vector<Document>;                         ///< Ordered sequence.
  using Object = std::map<std::string, Document, std::less<>>; ///< Unique UTF-8 keys.
  /// Null, boolean, signed integer, floating point, UTF-8 string, TOML date/time or container.
  std::variant<std::nullptr_t, bool, std::int64_t, double, std::string, DocumentDateTime, Array, Object>
      value{ nullptr };
  /// Compare types and values recursively. IEEE NaN values compare unequal.
  bool operator==(const Document &) const = default;
};

/// Bounds applied independently to input and output. Root counts as one value at depth zero.
struct DocumentLimits {
  std::size_t bytes{ 16 * 1024 * 1024 }; ///< Maximum encoded bytes.
  std::size_t depth{ 64 };               ///< Maximum child depth, capped at 128 even if raised.
  std::size_t values{ 256 * 1024 };      ///< Includes containers but not object keys.
};

/// Return true if the given codec is compiled in. Unavailable codecs report Unsupported.
[[nodiscard]] DUNE_DATA_FORMATS_API bool SupportsDocument(DocumentFormat format) noexcept;

/// Parse UTF-8 without borrowing input. Reject duplicate keys. InvalidData syntax
/// diagnostics include a one-based line and byte column. Limits return LimitExceeded.
[[nodiscard]] DUNE_DATA_FORMATS_API std::expected<Document, Error>
ParseDocument(DocumentFormat format, std::string_view text, DocumentLimits limits = {});

/// Serialize an owned tree. JSON uses spaces per level (zero for compact output,
/// maximum eight). YAML and TOML use fixed formatting. Unrepresentable values fail.
[[nodiscard]] DUNE_DATA_FORMATS_API std::expected<std::string, Error>
WriteDocument(DocumentFormat format, const Document &document, unsigned indent = 2,
              DocumentLimits limits = {});

/// Bounded ReadBytes followed by ParseDocument. No application or window is needed.
[[nodiscard]] DUNE_DATA_FORMATS_API std::expected<Document, Error>
LoadDocument(DocumentFormat format, const std::filesystem::path &path, DocumentLimits limits = {});

/// Encode before touching the destination, then WriteText. Atomic replacement is
/// the default. Rewrites omit comments and original formatting.
[[nodiscard]] DUNE_DATA_FORMATS_API std::expected<void, Error>
SaveDocument(DocumentFormat format, const std::filesystem::path &path, const Document &document,
             WriteMode mode = WriteMode::Atomic, unsigned indent = 2, DocumentLimits limits = {});
/// @}
} // namespace dune
