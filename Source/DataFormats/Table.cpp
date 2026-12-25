#include "../Core/Utf8.hpp"

#include <utility>

#include <Dune/DataFormats/Table.hpp>

namespace dune {
namespace {
// Keep application exceptions from the sink distinct from decoder diagnostics.
struct TableFailure {
  Error error;
};

[[noreturn]] void Report(ErrorCode code, std::size_t record, std::size_t field, std::string_view message) {
  throw TableFailure{ Error{ code, "record " + std::to_string(record) + ", field " + std::to_string(field) +
                                       ": " + std::string{ message } } };
}

char Separator(Delimiter delimiter) {
  if (!SupportsTables()) {
    Report(ErrorCode::Unsupported, 1, 1, "table codec unavailable");
  }
  switch (delimiter) {
  case Delimiter::Comma:
    return ',';
  case Delimiter::Tab:
    return '\t';
  default:
    Report(ErrorCode::InvalidArgument, 1, 1, "invalid delimiter");
  }
}

struct Encoder {
  TableOptions options;
  char delimiter{ Separator(options.delimiter) };
  std::size_t records{}, width{};
  std::string text{};

  void Record(const TableRow &row) {
    ++records;
    if (records > options.records) {
      Report(ErrorCode::LimitExceeded, records, 1, "record limit");
    }
    if (row.size() > options.columns) {
      Report(ErrorCode::LimitExceeded, records, options.columns + 1, "column limit");
    }
    if (row.size() > options.fields) {
      Report(ErrorCode::LimitExceeded, records, options.fields + 1, "field count limit");
    }
    if (row.empty() || (width && !options.allowUnevenRows && width != row.size())) {
      const auto field = row.size() < width ? row.size() + 1 : width + 1;
      Report(ErrorCode::InvalidArgument, records, field, "invalid row width");
    }
    options.fields -= row.size();
    width = row.size();
    const auto start = text.size();
    for (std::size_t i = 0; i < row.size(); ++i) {
      auto put = [&](char ch) {
        if (text.size() >= options.bytes || text.size() - start >= options.recordBytes) {
          Report(ErrorCode::LimitExceeded, records, i + 1, "record or table byte limit");
        }
        text += ch;
      };
      const auto &cell = row[i];
      if (cell.size() > options.fieldBytes) {
        Report(ErrorCode::LimitExceeded, records, i + 1, "field byte limit");
      }
      if (!detail::ValidUtf8(cell)) {
        Report(ErrorCode::InvalidData, records, i + 1, "invalid UTF-8");
      }
      if (i) {
        put(delimiter);
      }
      const bool quote = cell.find_first_of("\"\r\n") != std::string::npos || cell.contains(delimiter);
      if (quote) {
        put('"');
      }
      for (const char ch : cell) {
        if (ch == '"') {
          put('"');
        }
        put(ch);
      }
      if (quote) {
        put('"');
      }
    }
    if (options.bytes - text.size() < 2) {
      Report(ErrorCode::LimitExceeded, records, row.size(), "table byte limit");
    }
    text += "\r\n";
  }
};
} // namespace

bool SupportsTables() noexcept {
#ifdef DUNE_DATA_CSV
  return true;
#else
  return false;
#endif
}

TableReader::TableReader(TableOptions options) : options(options) {}

void TableReader::Fail(ErrorCode code, std::string_view message) const {
  Report(code, records + 1, row.size() + 1, message);
}

void TableReader::Field() {
  if (row.size() >= options.columns || !options.fields) {
    Fail(ErrorCode::LimitExceeded, "column or field count limit");
  }
  if (!detail::ValidUtf8(cell)) {
    Fail(ErrorCode::InvalidData, "invalid UTF-8");
  }
  row.push_back(std::move(cell));
  --options.fields;
  cell.clear();
  state = State::Start;
}

void TableReader::Record(const TableSink &sink) {
  Field();
  // Extra columns fail at the separator. For a short record, report the first
  // missing field after consuming the last field that was actually present.
  if (records && !options.allowUnevenRows && width != row.size()) {
    Fail(ErrorCode::InvalidData, "uneven row width");
  }
  width = row.size();
  recordBytes = 0;
  ++records;
  sink(std::move(row), options.header && records == 1);
  row.clear();
}

std::expected<void, Error> TableReader::Feed(std::string_view chunk, const TableSink &sink) try {
  const char separator = Separator(options.delimiter);
  if (state == State::Done) {
    Fail(ErrorCode::InvalidState, "reader already finished");
  }
  if (!sink) {
    Fail(ErrorCode::InvalidArgument, "missing record callback");
  }
  for (const char ch : chunk) {
    if (bytes >= options.bytes) {
      Fail(ErrorCode::LimitExceeded, "table byte limit");
    }
    ++bytes;
    if (std::exchange(afterCr, false) && ch == '\n') {
      continue;
    }
    if (records >= options.records) {
      Fail(ErrorCode::LimitExceeded, "record limit");
    }
    if (state != State::Quoted && (ch == '\r' || ch == '\n')) {
      Record(sink);
      afterCr = ch == '\r';
      continue;
    }
    if (recordBytes >= options.recordBytes) {
      Fail(ErrorCode::LimitExceeded, "record byte limit");
    }
    ++recordBytes;
    if (row.size() >= options.columns || !options.fields) {
      Fail(ErrorCode::LimitExceeded, "column or field count limit");
    }
    if (state != State::Quoted && ch == separator) {
      Field();
      if (row.size() >= options.columns || !options.fields) {
        Fail(ErrorCode::LimitExceeded, "column or field count limit");
      }
      if (width && !options.allowUnevenRows && row.size() == width) {
        Fail(ErrorCode::InvalidData, "uneven row width");
      }
      continue;
    }
    if (ch == '"') {
      switch (state) {
      case State::Start:
        state = State::Quoted;
        continue;
      case State::Quoted:
        state = State::Closing;
        continue;
      case State::Closing:
        state = State::Quoted;
        break;
      default:
        Fail(ErrorCode::InvalidData, "quote in unquoted field");
      }
    } else if (state == State::Closing) {
      Fail(ErrorCode::InvalidData, "unexpected text after closing quote");
    } else if (state == State::Start) {
      state = State::Bare;
    }
    if (cell.size() >= options.fieldBytes) {
      Fail(ErrorCode::LimitExceeded, "field byte limit");
    }
    cell += ch;
  }
  return {};
} catch (TableFailure &failure) {
  state = State::Done;
  return std::unexpected(std::move(failure.error));
}

std::expected<void, Error> TableReader::Finish(const TableSink &sink) try {
  if (auto result = Feed({}, sink); !result) {
    return result;
  }
  if (state == State::Quoted) {
    Fail(ErrorCode::InvalidData, "unterminated quoted field");
  }
  if (recordBytes) {
    Record(sink);
  }
  if (options.header && !records) {
    Fail(ErrorCode::InvalidData, "missing header");
  }
  state = State::Done;
  return {};
} catch (TableFailure &failure) {
  state = State::Done;
  return std::unexpected(std::move(failure.error));
}

std::expected<Table, Error> ParseTable(std::string_view text, TableOptions options) try {
  if (text.size() > options.bytes) {
    // Locate the first excess byte without allocating any rows or cell storage.
    // Doubled quotes toggle twice, leaving the following byte quoted.
    const auto separator = Separator(options.delimiter);
    std::size_t record = 1, field = 1;
    bool quoted = false, afterCr = false;
    for (char ch : text.substr(0, options.bytes)) {
      if (std::exchange(afterCr, false) && ch == '\n') {
        continue;
      }
      if (ch == '"') {
        quoted = !quoted;
      } else if (!quoted && (ch == '\r' || ch == '\n')) {
        ++record;
        field = 1;
        afterCr = ch == '\r';
      } else if (!quoted && ch == separator) {
        ++field;
      }
    }
    Report(ErrorCode::LimitExceeded, record, field, "table byte limit");
  }
  Table table;
  TableReader reader{ options };
  TableSink sink = [&](TableRow row, bool header) {
    if (header) {
      table.header = std::move(row);
    } else {
      table.rows.push_back(std::move(row));
    }
  };
  if (auto result = reader.Feed(text, sink); !result) {
    return std::unexpected(result.error());
  }
  if (auto result = reader.Finish(sink); !result) {
    return std::unexpected(result.error());
  }
  return table;
} catch (TableFailure &failure) {
  return std::unexpected(std::move(failure.error));
}

std::expected<std::string, Error> WriteRow(const TableRow &row, TableOptions options) try {
  Encoder encoder{ options };
  encoder.Record(row);
  return std::move(encoder.text);
} catch (TableFailure &failure) {
  return std::unexpected(std::move(failure.error));
}

std::expected<std::string, Error> WriteTable(const Table &table, TableOptions options) try {
  Encoder encoder{ options };
  if (table.header) {
    encoder.Record(*table.header);
  }
  for (const auto &row : table.rows) {
    encoder.Record(row);
  }
  return std::move(encoder.text);
} catch (TableFailure &failure) {
  return std::unexpected(std::move(failure.error));
}

std::expected<Table, Error> LoadTable(const std::filesystem::path &path, TableOptions options) {
  if (!SupportsTables()) {
    return std::unexpected(Error{ ErrorCode::Unsupported, "Table codec unavailable" });
  }
  // Validate UTF-8 at field boundaries to retain record and field diagnostics.
  auto bytes = ReadBytes(path, options.bytes);
  if (!bytes) {
    return std::unexpected(bytes.error());
  }
  return ParseTable({ reinterpret_cast<const char *>(bytes->data()), bytes->size() }, options);
}

std::expected<void, Error> SaveTable(const std::filesystem::path &path, const Table &table,
                                     TableOptions options, WriteMode mode) {
  auto text = WriteTable(table, options);
  if (!text) {
    return std::unexpected(text.error());
  }
  return WriteText(path, *text, mode);
}
} // namespace dune
