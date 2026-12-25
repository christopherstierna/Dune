# Settings and text tables

[Document reference](../Reference/DataFormats/Document.md) · [Table reference](../Reference/DataFormats/Table.md) · [Settings example](../../Examples/DataFormats/Settings.cpp)

Link **`Dune::DataFormats`** and include [`<Dune/DataFormats.hpp>`](../../Include/Dune/DataFormats.hpp). This optional library uses [Core](Core.md) alone. It works before creating a window, on a worker thread or in a command-line utility. Each result owns its data. Synchronize concurrent changes to the same value or file.

## Run the settings example

From a checkout, run these commands with an existing [C++23 toolchain](../Guides/Build.md#prerequisites).

```sh
cmake -S . -B Build/Formats -G Ninja -DDUNE_DATA_FORMATS=ON -DDUNE_BUILD_EXAMPLES=ON
cmake --build Build/Formats --target DuneDataFormatsSettings
Build/Formats/Examples/DuneDataFormatsSettings
```

[Settings.cpp](../../Examples/DataFormats/Settings.cpp) prints three configurations containing `Primary+S` and a TSV row whose ID is still `00123`. Pass a new directory name such as `Build/EditedSettings` to save the four files and reload the configurations. The example declines to overwrite an existing directory.

For an installed package, request `find_package(Dune 1.1 CONFIG REQUIRED COMPONENTS DataFormats)` and link `target_link_libraries(MyApp PRIVATE Dune::DataFormats)`. For embedding, set `DUNE_DATA_FORMATS=ON` before adding Dune. The module defaults to off and needs no parser packages. The [built-in codecs](../../CMake/DataFormats.cmake) can be disabled independently with advanced settings `DUNE_DATA_JSON`, `DUNE_DATA_YAML`, `DUNE_DATA_TOML` and `DUNE_DATA_CSV`. The last controls both CSV and TSV. Check `SupportsDocument(format)` or `SupportsTables()` when consuming a custom build. Disabled formats return `ErrorCode::Unsupported`.

## Edit a configuration

[Document.hpp](../../Include/Dune/DataFormats/Document.hpp) defines one owned tree for JSON, YAML and TOML. Select the syntax explicitly. Use `ParseDocument` and `WriteDocument` in memory or `LoadDocument` and `SaveDocument` for a `std::filesystem::path`. Here the input is a known literal, so the object and key accesses have a known shape.

```cpp
#include <iostream>
#include <Dune/DataFormats.hpp>

int main() {
  using namespace dune;
  constexpr auto format = DocumentFormat::Json;
  auto doc = ParseDocument(format, R"({"keys":{"save":"S"},"count":3})");
  if (!doc) {
    std::cerr << doc.error().Message() << '\n';
    return 1;
  }
  auto &keys = std::get<Document::Object>(doc->value).at("keys");
  std::get<Document::Object>(keys.value).at("save").value = std::string{ "Primary+S" };
  auto text = WriteDocument(format, *doc, 2);
  if (!text) {
    std::cerr << text.error().Message() << '\n';
    return 1;
  }
  std::cout << *text << '\n';
}
```

For external input, check `std::get_if<Document::Object>(&doc->value)` and use `find` before each access. A syntactically valid document can still have the wrong schema. `Document::value` holds null, `bool`, `std::int64_t`, `double`, UTF-8 `std::string`, `DocumentDateTime`, `Document::Array` or `Document::Object`. Copies are deep. Object keys are case-sensitive and sorted by byte. Rewrites omit comments, original key ordering and whitespace. Duplicate keys fail with `InvalidData` and a one-based line and byte column in `Error::Message()`.

`DocumentLimits` defaults to 16 MiB encoded, 262,144 values and depth 64. Every container and scalar counts once, including the root at depth zero. Keys do not count. Depth has a hard ceiling of 128. Input and output have separate checks, so indentation may make a valid input exceed an output budget. A limit failure returns `LimitExceeded`. The file readers use bounded `ReadBytes` and validate UTF-8 while parsing. File writers encode completely before calling `WriteText`. They default to `WriteMode::Atomic` and propagate [Core file errors](../../Include/Dune/Core/File.hpp). Create the parent directory explicitly.

### JSON

Use `DocumentFormat::Json`. Output defaults to two spaces, accepts up to eight and becomes compact with zero. Strings support JSON escapes including valid UTF-16 surrogate pairs. Integers must fit in signed 64 bits. Decimal fractions and exponent forms become finite doubles. Numeric conversion errors, including out-of-range values, fail. A floating-point value such as `3.0` stays floating point on reload. Convert TOML date/time values to strings explicitly before exporting as JSON or YAML.

### YAML configuration subset

Use `DocumentFormat::Yaml` for a single document. Space-indented mappings and sequences can nest. One-line flow lists and mappings, comments, optional standalone `---` and `...` markers, quoted strings, and literal (`|`) or folded (`>`) multiline text with optional `+` or `-` chomping are supported.

```yaml
keys:
  save: "Primary+S"
profiles:
  - name: "true"
    sizes: [12, 14]
    note: |-
      Two lines
      of text
```

Mapping keys are strings. An empty value, `~` and the standard lower, title and upper case forms of `null` resolve to null. The same case variants of `true` and `false` resolve to booleans. Use JSON decimal syntax for numbers. Quote numeric-looking text such as `"00123"`. Single quotes double an apostrophe. Double quotes support JSON-style escapes for Unicode scalars and eight-digit `\U` escapes. The writer emits block collections and quotes all strings, including keys. An input string such as `"true"` therefore stays a string.

This subset excludes tabs in indentation, multiple documents, multiline flow collections, complex keys, implicit multiline plain strings and explicit block indentation indicators. Tags, anchors, aliases, directives and merge keys return `Unsupported`. Use the supported syntax above when interoperating with general YAML tools.

### TOML

Use `DocumentFormat::Toml` with an object root. The reader accepts bare and quoted keys, dotted paths, nested tables, arrays, inline tables, arrays of tables, basic and literal strings, and triple-quoted multiline strings. Duplicate assignments, redefined tables and attempts to extend a sealed inline table fail. The writer groups values into sections and emits arrays of objects as repeated table headers.

```toml
keys."save.as" = "Primary+Shift+S"
updated = 2026-12-25T18:00:00+01:00

[[profile]]
name = 'Draft'
scale = 1.0
```

Decimal and base-prefixed integers become signed 64-bit values. Floats include `inf` and `nan`. Base prefixes and digit separators disappear on rewrite. `DocumentDateTime` distinguishes dates, local times, local date-times and offset date-times with `DateTimeKind`. The validated literal retains fractional precision and offset spelling. TOML has no null value. A null child returns `Unsupported` and a non-object root returns `InvalidArgument`.

## Convert CSV to TSV

[Table.hpp](../../Include/Dune/DataFormats/Table.hpp) keeps every cell as a UTF-8 string. For a small table, use `ParseTable` or `LoadTable` with `{ .header = true }`, edit `table->rows` and pass `{ .delimiter = Delimiter::Tab }` to `WriteTable` or `SaveTable`. Parsing with a header requires the first record and places it in `Table::header`. Writers emit the header whenever that optional is present.

For a large table, call `TableReader::Feed` with successive byte chunks, then `Finish` once. This complete program splits a quoted field across two chunks. It prints a TSV header and a contact with ID `00123`.

```cpp
#include <iostream>
#include <Dune/DataFormats.hpp>

int main() {
  using namespace dune;
  TableReader reader{ { .header = true } };
  bool failed = false;
  TableSink sink = [&](TableRow row, bool header) {
    if (!header) {
      row.at(1) += " (edited)";
    }
    auto line = WriteRow(row, { .delimiter = Delimiter::Tab });
    if (line) {
      std::cout << *line;
    } else {
      std::cerr << line.error().Message() << '\n';
      failed = true;
    }
  };
  for (auto chunk : { "id,name\r\n00123,\"Åsa,", " Dani\"" }) {
    if (auto result = reader.Feed(chunk, sink); !result) {
      std::cerr << result.error().Message() << '\n';
      return 1;
    }
  }
  if (auto result = reader.Finish(sink); !result) {
    std::cerr << result.error().Message() << '\n';
    return 1;
  }
  return failed || !std::cout;
}
```

The callback runs synchronously and takes ownership of one row. The reader retains only the current record between calls. Do not reenter it. If a later record fails, previously delivered rows remain delivered. Discard the reader after failure. Caller exceptions propagate. `WriteRow` returns one encoded record including CRLF. Each call checks its own limits. For streamed output the application controls the overall width and byte budget.

* Both delimiters accept CRLF, LF and CR. Double quotes enclose fields containing a delimiter, quote or line break. A doubled quote inside a quoted field represents one quote. Quoted newlines, trailing empty fields and spaces are preserved. Writers use CRLF.
* An empty record represents one empty field. Empty input contains no records. Each row must match the first record's width unless `allowUnevenRows` is set. Invalid quoting and inconsistent widths identify the one-based record and field.
* By default `TableOptions` permits 1 MiB per decoded field, 4 MiB per encoded record excluding its line terminator and 4,096 columns. The whole table, including its header, can contain up to 64 MiB, 1,048,576 records and 4,194,304 fields. These limits also apply across incremental reads. Raise the cumulative limits explicitly for larger streams.

See the [round-trip and malformed-input tests](../../Tests/DataFormats.cpp) and [reader fuzz target](../../Tests/FuzzDataFormats.cpp) for boundary cases.
