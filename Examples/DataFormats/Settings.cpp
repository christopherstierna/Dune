#include <iostream>

#include <Dune/DataFormats.hpp>

namespace {
int Report(const dune::Error &error) {
  std::cerr << error.Message() << '\n';
  return 1;
}

struct Sample {
  dune::DocumentFormat format;
  std::string_view filename;
  std::string_view source;
};
} // namespace

int main(int argc, char **argv) {
  using namespace dune;
  using enum DocumentFormat;
  std::optional<std::filesystem::path> output;
  if (argc > 1) {
    output = argv[1];
    std::error_code error;
    if (!std::filesystem::create_directory(*output, error)) {
      std::cerr << "Choose a new, writable directory for the example files.\n";
      return 1;
    }
  }

  constexpr Sample samples[]{ { Json, "Settings.json", R"({"keys":{"save":"S"},"recent":[1,2]})" },
                              { Yaml, "Settings.yaml", "keys:\n  save: S\nrecent: [1, 2]\n" },
                              { Toml, "Settings.toml", "keys.save = 'S'\nupdated = 2026-12-25\n" } };
  for (const auto &sample : samples) {
    const auto format = sample.format;
    if (!SupportsDocument(format)) {
      continue;
    }
    auto settings = ParseDocument(format, sample.source);
    if (!settings) {
      return Report(settings.error());
    }
    auto &keys = std::get<Document::Object>(settings->value).at("keys");
    std::get<Document::Object>(keys.value).at("save").value = std::string{ "Primary+S" };
    auto text = WriteDocument(format, *settings);
    if (!text) {
      return Report(text.error());
    }
    std::cout << sample.filename << '\n' << *text << '\n';
    if (output) {
      const auto path = *output / sample.filename;
      if (auto result = SaveDocument(format, path, *settings); !result) {
        return Report(result.error());
      }
      if (LoadDocument(format, path) != *settings) {
        std::cerr << "Could not reload " << sample.filename << '\n';
        return 1;
      }
    }
  }

  if (SupportsTables()) {
    auto contacts = ParseTable("id,name\n00123,Dani\n", { .header = true });
    if (!contacts) {
      return Report(contacts.error());
    }
    contacts->rows[0][1] = "Dani, Åberg";
    const TableOptions tsv{ .delimiter = Delimiter::Tab, .header = true };
    auto text = WriteTable(*contacts, tsv);
    if (!text) {
      return Report(text.error());
    }
    std::cout << "Contacts.tsv\n" << *text;
    if (output) {
      if (auto result = SaveTable(*output / "Contacts.tsv", *contacts, tsv); !result) {
        return Report(result.error());
      }
    }
  }
}
