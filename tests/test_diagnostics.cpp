#include "harness.hpp"

#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>
#include <utility>
#include <vector>

#include "checker.hpp"
#include "cli.hpp"
#include "parser.hpp"

using namespace loomwright;

namespace {

struct TemporaryScript {
    std::filesystem::path path;

    ~TemporaryScript() {
        std::error_code error;
        std::filesystem::remove(path, error);
    }
};

struct TemporaryDirectory {
    std::filesystem::path path;

    explicit TemporaryDirectory(std::filesystem::path directory) : path(std::move(directory)) {
        std::error_code error;
        std::filesystem::remove_all(path, error);
        std::filesystem::create_directories(path, error);
    }

    ~TemporaryDirectory() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

void write_script(const std::filesystem::path& path, const std::string& source) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream << source;
}

const char* const kGoodScript = R"LOOMWRIGHT(loom "good" {
    when app starts {
        log "ok"
    }
}
)LOOMWRIGHT";

const char* const kBadScript = R"LOOMWRIGHT(loom "bad" {
    when app starts {
        key NOTAKEY tap
    }
}
)LOOMWRIGHT";

}  // namespace

TEST_CASE(parser_records_statement_and_expression_columns) {
    const Script script = parse(R"LOOMWRIGHT(loom "cols" {
    when app starts {
        set total = 1 + 2 * 3
    }
}
)LOOMWRIGHT");
    const Node& event = script.events.at(0);
    CHECK_EQ(event.line, 2);
    CHECK_EQ(event.column, 5);

    const Node& set = event.body.at(0);
    CHECK_EQ(set.line, 3);
    CHECK_EQ(set.column, 9);

    const Expr& sum = *set.exprs.at(0);
    CHECK_TRUE(sum.kind == Expr::Kind::Binary);
    CHECK_EQ(sum.line, 3);
    CHECK_EQ(sum.column, 23);
    CHECK_EQ(sum.args.size(), static_cast<size_t>(2));
    CHECK_EQ(sum.args.at(0)->column, 21);

    const Expr& product = *sum.args.at(1);
    CHECK_TRUE(product.kind == Expr::Kind::Binary);
    CHECK_EQ(product.column, 27);
    CHECK_EQ(product.args.at(0)->column, 25);
    CHECK_EQ(product.args.at(1)->column, 29);
}

TEST_CASE(parser_records_declaration_columns) {
    const Script script = parse(R"LOOMWRIGHT(loom "decls" {
    remap key CAPSLOCK to ESC
    gui "panel" {
        button go = "Go"
    }
    func twice(x) {
        return x * 2
    }
    when app starts {
        log twice(3)
    }
}
)LOOMWRIGHT");
    CHECK_EQ(script.remaps.at(0).line, 2);
    CHECK_EQ(script.remaps.at(0).column, 5);
    CHECK_EQ(script.panels.at(0).line, 3);
    CHECK_EQ(script.panels.at(0).column, 5);
    CHECK_EQ(script.panels.at(0).widgets.at(0).line, 4);
    CHECK_EQ(script.panels.at(0).widgets.at(0).column, 9);
    CHECK_EQ(script.functions.at(0).line, 6);
    CHECK_EQ(script.functions.at(0).column, 5);
    CHECK_EQ(script.events.at(0).line, 9);
    CHECK_EQ(script.events.at(0).column, 5);
}

TEST_CASE(checker_diagnostics_carry_columns) {
    const Script script = parse(R"LOOMWRIGHT(loom "bad" {
    when app starts {
        key NOTAKEY tap
        log missing_function(1)
    }
}
)LOOMWRIGHT");
    bool found_key = false;
    bool found_function = false;
    for (const auto& diagnostic : check_script(script)) {
        if (diagnostic.message.contains("Unknown key")) {
            CHECK_EQ(diagnostic.line, 3);
            CHECK_EQ(diagnostic.column, 9);
            found_key = true;
        }
        if (diagnostic.message.contains("Unknown function")) {
            CHECK_EQ(diagnostic.line, 4);
            CHECK_EQ(diagnostic.column, 13);
            found_function = true;
        }
    }
    CHECK_TRUE(found_key);
    CHECK_TRUE(found_function);
}

TEST_CASE(diagnostic_to_string_includes_a_column) {
    const Diagnostic with_column{"error", "bad", 3, 9};
    const Diagnostic without_column{"error", "bad", 3, 0};
    const Diagnostic without_line{"error", "bad", 0, 0};
    CHECK_EQ(with_column.to_string(), std::string("error: line 3:9: bad"));
    CHECK_EQ(without_column.to_string(), std::string("error: line 3: bad"));
    CHECK_EQ(without_line.to_string(), std::string("error: bad"));
}

TEST_CASE(format_diagnostic_renders_an_excerpt) {
    const std::string source = "loom \"x\" {\n    when key A goes down {\n    key NOTAKEY tap\n    }\n}\n";
    const Diagnostic diagnostic{"error", "Unknown key \"NOTAKEY\"", 3, 9};
    std::string expected = "broken.loom:3:9: error: Unknown key \"NOTAKEY\"\n";
    expected += "    3 |     key NOTAKEY tap\n";
    expected += "      | " + std::string(8, ' ') + "^";
    CHECK_EQ(format_diagnostic(source, "broken.loom", diagnostic), expected);
}

TEST_CASE(format_diagnostic_uses_a_wide_gutter) {
    std::string source;
    for (int line = 1; line <= 10; ++line) source += "line " + std::to_string(line) + "\n";
    const Diagnostic diagnostic{"error", "past the first digits", 10, 3};
    const std::string rendered = format_diagnostic(source, "wide.loom", diagnostic);
    CHECK_TRUE(rendered.contains("\n    10 | line 10\n"));
    CHECK_TRUE(rendered.ends_with("\n       |   ^"));
}

TEST_CASE(format_diagnostic_preserves_tab_indentation) {
    const std::string source = "\tkey NOTAKEY tap\n";
    const Diagnostic diagnostic{"error", "Unknown key \"NOTAKEY\"", 1, 6};
    const std::string rendered = format_diagnostic(source, "tabs.loom", diagnostic);
    CHECK_TRUE(rendered.contains("\n    1 | \tkey NOTAKEY tap\n"));
    CHECK_TRUE(rendered.ends_with("\n      | \t    ^"));
}

TEST_CASE(format_diagnostic_aligns_after_multibyte_text) {
    // `é` is two UTF-8 bytes but one column; the caret must not drift.
    const std::string source = "    log \"héllo\" + nope()\n";
    const Diagnostic diagnostic{"error", "Unknown function \"nope\"", 1, 19};
    const std::string rendered = format_diagnostic(source, "utf8.loom", diagnostic);
    CHECK_TRUE(rendered.ends_with("\n      | " + std::string(18, ' ') + "^"));
}

TEST_CASE(format_diagnostic_falls_back_without_a_source_line) {
    const Diagnostic no_line{"warning", "no location", 0, 0};
    CHECK_EQ(format_diagnostic("anything\n", "no-line.loom", no_line),
             std::string("no-line.loom: warning: no location"));

    const Diagnostic out_of_range{"error", "past the end", 99, 1};
    CHECK_EQ(format_diagnostic("one line\n", "short.loom", out_of_range),
             std::string("short.loom: error: line 99:1: past the end"));
}

TEST_CASE(cli_check_prints_a_source_excerpt) {
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / ("loomwright-check-" + std::to_string(::getpid()) + ".loom");
    {
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        stream << "loom \"broken\" {\n"
                  "    when app starts {\n"
                  "        key NOTAKEY tap\n"
                  "    }\n"
                  "}\n";
    }
    TemporaryScript cleanup{path};

    const auto captured = loomwright_test::capture_output([&]() {
        return run_cli({"--check", path.string()});
    });
    CHECK_EQ(captured.code, 2);
    CHECK_TRUE(captured.out.contains(path.string() + ":3:9:"));
    CHECK_TRUE(captured.out.contains("key NOTAKEY tap"));
    CHECK_TRUE(captured.out.ends_with("\n      |         ^\n"));
}

TEST_CASE(cli_check_directory_reports_mixed_scripts) {
    TemporaryDirectory directory(std::filesystem::temp_directory_path() /
                                  ("loomwright-check-mixed-" + std::to_string(::getpid())));
    const std::filesystem::path good = directory.path / "a_good.loom";
    const std::filesystem::path bad = directory.path / "b_bad.loom";
    write_script(good, kGoodScript);
    write_script(bad, kBadScript);

    const auto captured = loomwright_test::capture_output([&]() {
        return run_cli({"--check", directory.path.string()});
    });
    CHECK_EQ(captured.code, 2);
    CHECK_TRUE(captured.out.contains(good.string() + ": ok:"));
    CHECK_TRUE(captured.out.contains("OK: " + good.string() + " (good)"));
    CHECK_TRUE(captured.out.contains(bad.string() + ":3:9:"));
    CHECK_TRUE(captured.out.contains("Checked 2 script(s): 1 ok, 1 with errors."));
}

TEST_CASE(cli_check_directory_reports_all_clean) {
    TemporaryDirectory directory(std::filesystem::temp_directory_path() /
                                  ("loomwright-check-clean-" + std::to_string(::getpid())));
    const std::filesystem::path first = directory.path / "a.loom";
    const std::filesystem::path second = directory.path / "b.loom";
    write_script(first, kGoodScript);
    write_script(second, kGoodScript);

    const auto captured = loomwright_test::capture_output([&]() {
        return run_cli({"--check", directory.path.string()});
    });
    CHECK_EQ(captured.code, 0);
    CHECK_TRUE(captured.out.contains("OK: " + first.string() + " (good)"));
    CHECK_TRUE(captured.out.contains("OK: " + second.string() + " (good)"));
    CHECK_TRUE(captured.out.contains("Checked 2 script(s): 2 ok, 0 with errors."));
}

TEST_CASE(cli_check_directory_rejects_an_empty_directory) {
    TemporaryDirectory directory(std::filesystem::temp_directory_path() /
                                  ("loomwright-check-empty-" + std::to_string(::getpid())));

    const auto captured = loomwright_test::capture_output([&]() {
        return run_cli({"--check", directory.path.string()});
    });
    CHECK_EQ(captured.code, 2);
    CHECK_TRUE(captured.err.contains("no .loom scripts found in directory " + directory.path.string()));
}

TEST_CASE(cli_check_directory_ignores_nested_files) {
    TemporaryDirectory directory(std::filesystem::temp_directory_path() /
                                  ("loomwright-check-nested-" + std::to_string(::getpid())));
    const std::filesystem::path good = directory.path / "top.loom";
    write_script(good, kGoodScript);
    const std::filesystem::path nested_directory = directory.path / "nested";
    std::error_code error;
    std::filesystem::create_directories(nested_directory, error);
    write_script(nested_directory / "hidden.loom", kBadScript);

    const auto captured = loomwright_test::capture_output([&]() {
        return run_cli({"--check", directory.path.string()});
    });
    CHECK_EQ(captured.code, 0);
    CHECK_TRUE(captured.out.contains("Checked 1 script(s): 1 ok, 0 with errors."));
    CHECK_TRUE(!captured.out.contains("hidden.loom"));
    CHECK_TRUE(!captured.err.contains("hidden.loom"));
}
