#include "Check.hpp"

#include <chrono>
#include <limits>

#include <Dune/DataFormats.hpp>

namespace {
using namespace dune;
using enum DocumentFormat;

Document &At(Document &d, const std::string &key) {
  return std::get<Document::Object>(d.value).at(key);
}

void Bad(DocumentFormat format, std::string_view input, ErrorCode code = ErrorCode::InvalidData) {
  auto value = ParseDocument(format, input);
  CHECK(!value && value.error().Code() == code);
  CHECK(value.error().Message().contains("line ") && value.error().Message().contains("column "));
}

void CheckSettings(DocumentFormat format, std::string_view text, const std::filesystem::path &path) {
  if (!SupportsDocument(format)) {
    CHECK(ParseDocument(format, text).error().Code() == ErrorCode::Unsupported);
    CHECK(WriteDocument(format, {}).error().Code() == ErrorCode::Unsupported);
    CHECK(LoadDocument(format, path).error().Code() == ErrorCode::Unsupported);
    return;
  }
  CHECK(WriteText(path, text));
  auto settings = LoadDocument(format, path);
  if (!settings) {
    std::cerr << settings.error().Message() << '\n';
  }
  CHECK(settings);
  At(At(*settings, "keys"), "save").value = std::string{ "⌘S" };
  CHECK(SaveDocument(format, path, *settings));
  CHECK(LoadDocument(format, path) == *settings);
  const auto saved = ReadText(path);
  CHECK(saved && saved->contains("⌘S"));
  CHECK(ParseDocument(format, text, { .bytes = text.size() }));
  CHECK(ParseDocument(format, text, { .bytes = text.size() - 1 }).error().Code() == ErrorCode::LimitExceeded);
  CHECK(ParseDocument(format, text, { .depth = 1 }).error().Code() == ErrorCode::LimitExceeded);
  CHECK(ParseDocument(format, text, { .values = 1 }).error().Code() == ErrorCode::LimitExceeded);
  CHECK(WriteDocument(format, *settings, 2, { .depth = 1 }).error().Code() == ErrorCode::LimitExceeded);
  CHECK(WriteDocument(format, *settings, 2, { .values = 1 }).error().Code() == ErrorCode::LimitExceeded);
  CHECK(!SaveDocument(format, path, *settings, WriteMode::Atomic, 2, { .bytes = saved->size() - 1 }));
  CHECK(ReadText(path).value() == *saved);
  Bad(format, "\xc0\x80");
  CHECK(ParseDocument(format, "a\n \x80").error().Message().contains("line 2, column 2"));
}

void CheckJson() {
  if (!SupportsDocument(Json)) {
    return;
  }
  const auto document = ParseDocument(
      Json,
      R"({"flags":[true,false,null],"float":1e2,"min":-9223372036854775808,"max":9223372036854775807,"text":"\uD83C\uDF05\u0000"})");
  CHECK(document);
  const auto &map = std::get<Document::Object>(document->value);
  CHECK(std::get<double>(map.at("float").value) == 100.0);
  CHECK(std::get<std::int64_t>(map.at("min").value) == std::numeric_limits<std::int64_t>::min());
  CHECK(std::get<std::string>(map.at("text").value) == std::string{ "🌅\0", 5 });
  const auto compact = WriteDocument(Json, *document, 0);
  CHECK(compact && !compact->contains('\n'));
  CHECK(ParseDocument(Json, *compact) == *document);
  CHECK(WriteDocument(Json, *document)->contains("\n  "));
  CHECK(!WriteDocument(Json, *document, 9));
  CHECK(!WriteDocument(Json, Document{ std::numeric_limits<double>::infinity() }));
  for (auto input :
       { "[", "1.", "1.e3", "01", "1e9999", "-9223372036854775809", "9223372036854775808",
         R"({"a":1,"\u0061":2})", R"("\uD800")", R"("\uDC00")", "[1,]", "null x", "{]", "\"\\x41\"" }) {
    Bad(Json, input);
  }
  Bad(Json, std::string(512, '['), ErrorCode::LimitExceeded);
  CHECK(ParseDocument(Json, "[0]", { .depth = 1, .values = 2 }));
  CHECK(ParseDocument(Json, "[\n  x]").error().Message().contains("line 2, column 3"));
}

void CheckYaml() {
  if (!SupportsDocument(Yaml)) {
    return;
  }
  auto doc = ParseDocument(Yaml, R"(---
menu:
  - name: 'It''s ok'
    data: [1, false, "true", {a: null}]
    notes: |
      first
      second
  - name: next
blurb: >-
  first
  second
...
)");
  if (!doc) {
    std::cerr << doc.error().Message() << '\n';
  }
  CHECK(doc);
  auto &item = std::get<Document::Array>(At(*doc, "menu").value)[0];
  CHECK(std::get<std::string>(At(item, "notes").value) == "first\nsecond\n");
  CHECK(std::get<std::string>(At(*doc, "blurb").value) == "first second");
  CHECK(std::get<std::string>(std::get<Document::Array>(At(item, "data").value)[2].value) == "true");
  CHECK(ParseDocument(Yaml, *WriteDocument(Yaml, *doc)) == *doc);
  auto blocks = ParseDocument(Yaml, "keep: >+\r\n  a\r\n\r\n  b\r\n\r\n"
                                    "literal: |-\n  a\n    \n  b\n\n"
                                    "mixed: >\n  a\n\n    indented\n  b\n\n"
                                    "'<<': 'ordinary string'\n");
  CHECK(blocks);
  CHECK(std::get<std::string>(At(*blocks, "keep").value) == "a\nb\n\n");
  CHECK(std::get<std::string>(At(*blocks, "literal").value) == "a\n  \nb");
  CHECK(std::get<std::string>(At(*blocks, "mixed").value) == "a\n\n  indented\nb\n");
  CHECK(std::get<std::string>(At(*blocks, "<<").value) == "ordinary string");
  CHECK(ParseDocument(Yaml, *WriteDocument(Yaml, *blocks)) == *blocks);
  for (auto input : { "!app foo", "key: &x [1]", "value: *x", "x: [!!str false]", "a:\n  <<: *copy",
                      "<< : {x: 1}", "{<< : {x: 1}}", "? key: value" }) {
    Bad(Yaml, input, ErrorCode::Unsupported);
  }
  for (auto input : { "a: 1\na: 2", "a:\n  b: c\n d: e", "a: [1,", "a: 'unclosed", "a:\n\tb: 1" }) {
    Bad(Yaml, input);
  }
}

void CheckToml() {
  if (!SupportsDocument(Toml)) {
    return;
  }
  auto doc = ParseDocument(Toml, R"(shortcut."save.as" = "⌘S"
name = """
text
across lines"""
date = 2024-02-29
clock = 17:45:00.120
local = 2025-03-01 17:45:00
instant = 2025-03-01T17:45:00-03:00
number = 0xff_11
rate = +1_000.0
team = [{ name = "Linn" }, { name = 'Chris' }]
[[server]]
ports = [7000, 7001, # backup
]
[server.settings]
enabled = true
[[server]]
ports = [8000]
)");
  CHECK(doc);
  CHECK(std::get<DocumentDateTime>(At(*doc, "date").value).kind == DateTimeKind::Date);
  CHECK(std::get<DocumentDateTime>(At(*doc, "clock").value).kind == DateTimeKind::Time);
  CHECK(std::get<DocumentDateTime>(At(*doc, "local").value).kind == DateTimeKind::LocalDateTime);
  CHECK(std::get<DocumentDateTime>(At(*doc, "instant").value).kind == DateTimeKind::OffsetDateTime);
  CHECK(std::get<double>(At(*doc, "rate").value) == 1000.0);
  CHECK(std::get<std::int64_t>(At(*doc, "number").value) == 0xff11);
  CHECK(std::get<std::string>(At(*doc, "name").value) == "text\nacross lines");
  auto saved = WriteDocument(Toml, *doc);
  CHECK(saved && saved->contains("[[server]]"));
  CHECK(ParseDocument(Toml, *saved) == *doc);
  for (auto input : { "x=1\nx=2", "x=1\n[x]", "[[x]]\n[x]", "x.y=1\n[x]", "x={y=1}\nx.z=1", "[x]\n[x]",
                      "x=2023-02-29", "x=00:61:00", "x=1__2", "x=01", "x=0x_ff", "x=\"\"\"oops", "x=null" }) {
    Bad(Toml, input);
  }
  CHECK(!WriteDocument(Toml, Document{ true }));
}

void CheckTables(const std::filesystem::path &path) {
  if (!SupportsTables()) {
    CHECK(ParseTable("x").error().Code() == ErrorCode::Unsupported);
    CHECK(WriteRow({ "x" }).error().Code() == ErrorCode::Unsupported);
    return;
  }
  constexpr std::string_view input =
      "name,id,info,tail\r\n\"Åsa,\tY\",00123,\"\"\"yes\"\"\nsecond line\",\r\n";
  TableOptions options{ .header = true };
  auto table = ParseTable(input, options);
  CHECK(table && table->header && table->rows.size() == 1);
  CHECK(table->rows[0] == TableRow{ "Åsa,\tY", "00123", "\"yes\"\nsecond line", "" });
  TableReader reader{ options };
  Table received;
  TableSink sink = [&](TableRow row, bool header) {
    if (header) {
      received.header = std::move(row);
    } else {
      received.rows.push_back(std::move(row));
    }
  };
  for (const char &ch : input) {
    CHECK(reader.Feed({ &ch, 1 }, sink));
  }
  CHECK(reader.Finish(sink) && received == *table);
  CHECK(!reader.Finish(sink));
  table->rows[0][3] = "edited";
  options.delimiter = Delimiter::Tab;
  CHECK(SaveTable(path, *table, options));
  CHECK(LoadTable(path, options) == *table);
  CHECK(ParseTable(*WriteTable(*table, options), options) == *table);
  CHECK(ParseTable("x,\ny", { .allowUnevenRows = true })->rows.size() == 2);
  CHECK(WriteRow({ "", "x\"y", "" }).value() == ",\"x\"\"y\",\r\n");
  CHECK(ParseTable("x,", { .fieldBytes = 1, .recordBytes = 2, .columns = 2, .bytes = 2, .records = 1 }));
  for (auto shortRow : { "a,b,c\nx,y", "a,b,c\nx,y\r\n" }) {
    auto result = ParseTable(shortRow);
    CHECK(!result && result.error().Message().contains("record 2, field 3"));
  }
  constexpr std::string_view oversized = "a\tb\tc\r\nx\t\"a\"\"\n\tb\"\tend";
  auto tooLong = ParseTable(oversized, { .delimiter = Delimiter::Tab, .bytes = oversized.size() - 3 });
  CHECK(!tooLong && tooLong.error().Code() == ErrorCode::LimitExceeded);
  CHECK(tooLong.error().Message().contains("record 2, field 3"));
  CHECK(ParseTable("a,b\nc,d,e,f").error().Message().contains("record 2, field 3"));
  CHECK(!ParseTable("", { .header = true }));
  CHECK(!ParseTable("x,\xff"));
  CHECK(!ParseTable("x,y", { .columns = 1 }));
  CHECK(!ParseTable(",\n,", { .fields = 3 }));
  CHECK(!WriteTable(*table, { .fields = 7 }));
  CHECK(WriteBytes(path, std::as_bytes(std::span{ "x,y\n1,\xff", 7 })));
  CHECK(LoadTable(path).error().Message().contains("record 2, field 2"));
  CHECK(!ParseTable("x\ry", { .records = 1 }));
  CHECK(!WriteRow({ "abc" }, { .bytes = 4 }));
  CHECK(!WriteRow({ "abc" }, { .fieldBytes = 2 }));
  CHECK(!WriteRow({ "\"" }, { .recordBytes = 3 }));
  for (auto bad : { "x,y\n1,\"b", "x,y\n1,\"b\"y", "x,y\n1,b\"" }) {
    auto result = ParseTable(bad);
    CHECK(!result && result.error().Message().contains("record 2, field 2"));
  }
  for (TableOptions limited :
       { TableOptions{ .fieldBytes = 2 }, TableOptions{ .recordBytes = 4 }, TableOptions{ .bytes = 4 } }) {
    TableReader partial{ limited };
    CHECK(partial.Feed("x,\"a", sink));
    auto result = partial.Feed("bc\"", sink);
    CHECK(!result && result.error().Code() == ErrorCode::LimitExceeded);
  }
}
} // namespace

int main() {
  const auto dir =
      std::filesystem::temp_directory_path() /
      ("DuneFormats" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  CHECK(std::filesystem::create_directory(dir));
  const auto path = dir / u8"inställningar";
  CheckSettings(Json, R"({"keys":{"save":"ctrl+s"},"v":[1,2.0,null]})", path);
  CheckSettings(Yaml, "keys:\n  save: ctrl+s\nlist: [1,2.0,null]", path);
  CheckSettings(Toml, "keys.save = 'ctrl+s'\ncreated = 2026-12-25\ncount = 3\nrate = 3.0", path);
  CheckJson();
  CheckYaml();
  CheckToml();
  CheckTables(path);
  std::filesystem::remove(path);
  CHECK(std::filesystem::remove(dir));
}
