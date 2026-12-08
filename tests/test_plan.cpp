#include "harness.hpp"

#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>
#include <utility>

#include "cli.hpp"
#include "parser.hpp"
#include "plan.hpp"

using namespace loomwright;

namespace {

std::string plan_for(const std::string& source) {
    return format_plan(parse(source, "test.loom"));
}

size_t count_occurrences(const std::string& text, const std::string& needle) {
    size_t count = 0;
    size_t offset = 0;
    while ((offset = text.find(needle, offset)) != std::string::npos) {
        ++count;
        offset += needle.size();
    }
    return count;
}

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

}  // namespace

TEST_CASE(plan_header_and_options_are_self_contained) {
    const std::string plan = plan_for(R"LOOMWRIGHT(loom "opts" {
    option output = "ydotool"
    option panic = "none"
    when app starts {
        log "ok"
    }
}
)LOOMWRIGHT");

    CHECK_TRUE(plan.starts_with("Loomwright plan: opts (test.loom)\n"));
    CHECK_TRUE(plan.contains("\nOptions\n"));
    CHECK_TRUE(plan.contains("  output: \"ydotool\"\n"));
    CHECK_TRUE(plan.contains("  panic: \"none\" (panic key disabled)\n"));
    CHECK_TRUE(plan.contains("  input: \"auto\" (shared input broker by default; --input-mode direct bypasses it)\n"));
    CHECK_TRUE(plan.contains("  compositor: \"auto\"\n"));
    CHECK_TRUE(plan.contains("  screen: \"auto\"\n"));
    CHECK_TRUE(plan.contains("  allow_launch: false (launch actions are denied)\n"));
}

TEST_CASE(plan_lists_events_with_lines_chords_and_intervals) {
    const std::string plan = plan_for(R"LOOMWRIGHT(loom "events" {
    gui "controls" {
        button apply = "Apply"
    }
    when app starts {
        log "hi"
    }
    when key A goes down {
        log "a"
    }
    when key CTRL+ALT+T goes down {
        log "t"
    }
    when mouse right stays held every 250ms {
        log "m"
    }
    when timer every 2s {
        log "tick"
    }
    when gui apply clicked {
        log "clicked"
    }
    when gui window closes {
        log "closed"
    }
}
)LOOMWRIGHT");

    CHECK_TRUE(plan.contains("\nEvents (7)\n"));
    CHECK_TRUE(plan.contains("  line 5: app starts (startup event)\n"));
    CHECK_TRUE(plan.contains("  line 8: key A goes down\n"));
    CHECK_TRUE(plan.contains("  line 11: key CTRL+ALT+T goes down\n"));
    CHECK_TRUE(plan.contains("  line 14: mouse right stays held every 0.25s\n"));
    CHECK_TRUE(plan.contains("  line 17: timer every 2s\n"));
    CHECK_TRUE(plan.contains("  line 20: gui apply clicked\n"));
    CHECK_TRUE(plan.contains("  line 23: gui window closes (GUI close event)\n"));
}

TEST_CASE(plan_collects_input_claims_remaps_and_holds) {
    const std::string plan = plan_for(R"LOOMWRIGHT(loom "input" {
    remap key F10 to ENTER
    when key A goes down {
        consume key A
        mouse left hold as spot_a
        cursor warp 1, 2
    }
    when key A goes up {
        mouse left free as spot_a
    }
}
)LOOMWRIGHT");

    CHECK_TRUE(plan.contains("\nInput\n"));
    CHECK_TRUE(plan.contains("  consumed keys: A\n"));
    CHECK_TRUE(plan.contains("  remaps: F10 -> ENTER\n"));
    CHECK_TRUE(plan.contains("  mouse buttons: left\n"));
    CHECK_TRUE(plan.contains("  hold tokens: spot_a (1 hold, 1 free)\n"));
    CHECK_TRUE(plan.contains("  pointer motion: yes (cursor/scroll use a uinput pointer)\n"));
}

TEST_CASE(plan_collects_nested_statements_without_executing_them) {
    const std::string plan = plan_for(R"LOOMWRIGHT(loom "nested" {
    when key A goes down {
        for i = 1 to 3 {
            if i > 1 {
                key B tap
                cursor move 1, 1
            } else {
                scroll 0, 1
            }
        }
        while true {
            break
        }
    }
}
)LOOMWRIGHT");

    CHECK_TRUE(plan.contains("  pointer motion: yes (cursor/scroll use a uinput pointer)\n"));
    CHECK_TRUE(plan.contains("  typing/keys: yes (may use ydotool when auto selects it)\n"));
    CHECK_TRUE(plan.contains("  consumed keys: none\n"));
}

TEST_CASE(plan_lists_gui_panels_widgets_and_handlers) {
    const std::string plan = plan_for(R"LOOMWRIGHT(loom "gui" {
    gui "controls" {
        label "Ready"
        input name = "Ada"
        button apply = "Apply"
    }
    when gui apply clicked {
        log "clicked"
    }
    when gui window closes {
        log "closed"
    }
}
)LOOMWRIGHT");

    CHECK_TRUE(plan.contains("\nGUI\n"));
    CHECK_TRUE(plan.contains("  panel \"controls\" (line 2)\n"));
    CHECK_TRUE(plan.contains("    label \"Ready\"\n"));
    CHECK_TRUE(plan.contains("    input name = \"Ada\"\n"));
    CHECK_TRUE(plan.contains("    button apply = \"Apply\"\n"));
    CHECK_TRUE(plan.contains("  handlers: apply clicked (line 7), window closes (line 10)\n"));
}

TEST_CASE(plan_lists_user_functions_and_parameter_counts) {
    const std::string plan = plan_for(R"LOOMWRIGHT(loom "funcs" {
    func speak(name, detail) {
        log name + detail
    }
    func noop() {
        return 1
    }
    when app starts {
        log "ok"
    }
}
)LOOMWRIGHT");

    CHECK_TRUE(plan.contains("\nFunctions\n"));
    CHECK_TRUE(plan.contains("  speak(2 parameters)\n"));
    CHECK_TRUE(plan.contains("  noop(0 parameters)\n"));
}

TEST_CASE(plan_reports_launch_actions_and_permission) {
    const std::string denied = plan_for(R"LOOMWRIGHT(loom "denied" {
    when app starts {
        launch "konsole"
    }
}
)LOOMWRIGHT");
    CHECK_TRUE(denied.contains(
        "  launch actions: 1 action (denied at runtime; set allow_launch = true)\n"));

    const std::string allowed = plan_for(R"LOOMWRIGHT(loom "allowed" {
    option allow_launch = true
    when app starts {
        launch "konsole"
    }
}
)LOOMWRIGHT");
    CHECK_TRUE(allowed.contains(
        "  launch actions: 1 action (allowed by allow_launch = true)\n"));
    CHECK_TRUE(allowed.contains("  allow_launch: true (launch actions are allowed)\n"));
}

TEST_CASE(plan_handles_an_empty_script) {
    const std::string plan = plan_for("loom \"empty\" {\n    when app starts {\n    }\n}\n");

    CHECK_TRUE(plan.starts_with("Loomwright plan: empty (test.loom)\n"));
    CHECK_TRUE(plan.contains("\nEvents (1)\n  line 2: app starts (startup event)\n"));
    CHECK_TRUE(plan.contains("  consumed keys: none\n  remaps: none\n  mouse buttons: none\n  hold tokens: none\n"));
    CHECK_TRUE(plan.contains("  backend: \"auto\"\n  pointer motion: no\n  typing/keys: no\n"));
    CHECK_TRUE(plan.contains("  panels: none\n  handlers: none\n"));
    CHECK_TRUE(plan.contains("\nFunctions\n  none\n"));
}

TEST_CASE(cli_plan_prints_the_header_and_returns_zero) {
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / ("loomwright-plan-" + std::to_string(::getpid()) + ".loom");
    write_script(path, R"LOOMWRIGHT(loom "cli-plan" {
    when key F8 goes down {
        log "ok"
    }
}
)LOOMWRIGHT");
    TemporaryScript cleanup{path};

    const auto captured = loomwright_test::capture_output([&]() {
        return run_cli({"--plan", path.string()});
    });
    CHECK_EQ(captured.code, 0);
    CHECK_TRUE(captured.out.starts_with("Loomwright plan: cli-plan (" + path.string() + ")\n"));
    CHECK_TRUE(captured.out.contains("  line 2: key F8 goes down\n"));
    CHECK_TRUE(captured.err.empty());
}

TEST_CASE(cli_plan_accepts_the_no_extension_shorthand) {
    TemporaryDirectory directory(std::filesystem::temp_directory_path() /
                                  ("loomwright-plan-shorthand-" + std::to_string(::getpid())));
    const std::filesystem::path path = directory.path / "demo.loom";
    write_script(path, "loom \"demo\" {\n    when app starts {\n    }\n}\n");

    const auto captured = loomwright_test::capture_output([&]() {
        return run_cli({"--plan", (directory.path / "demo").string()});
    });
    CHECK_EQ(captured.code, 0);
    CHECK_TRUE(captured.out.starts_with("Loomwright plan: demo (" + path.string() + ")\n"));
}

TEST_CASE(cli_plan_returns_two_with_a_caret_for_a_bad_script) {
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / ("loomwright-plan-bad-" + std::to_string(::getpid()) + ".loom");
    write_script(path, R"LOOMWRIGHT(loom "bad" {
    when app starts {
        key NOTAKEY tap
    }
}
)LOOMWRIGHT");
    TemporaryScript cleanup{path};

    const auto captured = loomwright_test::capture_output([&]() {
        return run_cli({"--plan", path.string()});
    });
    CHECK_EQ(captured.code, 2);
    CHECK_TRUE(captured.out.contains(path.string() + ":3:9: error:"));
    CHECK_TRUE(captured.out.contains("key NOTAKEY tap"));
    CHECK_TRUE(captured.out.contains("\n      |         ^\n"));
    CHECK_TRUE(!captured.out.contains("Loomwright plan:"));
}

TEST_CASE(cli_plan_rejects_a_directory) {
    TemporaryDirectory directory(std::filesystem::temp_directory_path() /
                                  ("loomwright-plan-directory-" + std::to_string(::getpid())));
    write_script(directory.path / "demo.loom", "loom \"demo\" {\n    when app starts {\n    }\n}\n");

    const auto captured = loomwright_test::capture_output([&]() {
        return run_cli({"--plan", directory.path.string()});
    });
    CHECK_EQ(captured.code, 2);
    CHECK_TRUE(captured.err.contains("--plan takes one script, not a directory"));
    CHECK_TRUE(captured.err.contains("use --check for directory scans"));
    CHECK_TRUE(captured.out.empty());
}

TEST_CASE(cli_plan_and_run_are_a_usage_error) {
    const auto captured = loomwright_test::capture_output([&]() {
        return run_cli({"--plan", "one.loom", "--run", "two.loom"});
    });
    CHECK_EQ(captured.code, 2);
    CHECK_TRUE(captured.err.contains("argument --run: not allowed with argument --plan"));
}

TEST_CASE(cli_plan_shows_checker_warnings_once_without_failing) {
    TemporaryDirectory directory(std::filesystem::temp_directory_path() /
                                  ("loomwright-plan-warning-" + std::to_string(::getpid())));
    const std::filesystem::path path = directory.path / "warning.loom";
    write_script(path, R"LOOMWRIGHT(loom "warning" {
    when key A goes down {
        mouse left hold as stuck
    }
}
)LOOMWRIGHT");

    const auto captured = loomwright_test::capture_output([&]() {
        return run_cli({"--plan", path.string()});
    });
    CHECK_EQ(captured.code, 0);
    CHECK_EQ(count_occurrences(captured.out, "is never freed"), static_cast<size_t>(1));
    CHECK_TRUE(captured.out.contains("  hold tokens: stuck (1 hold, 0 frees)\n"));
    CHECK_TRUE(captured.out.contains("Loomwright plan: warning ("));
}
