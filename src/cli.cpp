#include "cli.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <unistd.h>
#include <vector>

#include "checker.hpp"
#include "docs.hpp"
#include "errors.hpp"
#include "input.hpp"
#include "input_broker.hpp"
#include "mousepos.hpp"
#include "parser.hpp"
#include "plan.hpp"
#include "runtime.hpp"
#include "subprocess.hpp"
#include "wayland_native.hpp"

#ifndef LOOMWRIGHT_VERSION
#define LOOMWRIGHT_VERSION "0.0.0"
#endif

namespace loomwright {
namespace {

const char* kMarker = "loomwright: ";

std::string expand_home(const std::string& name) {
    if (name.empty() || name.front() != '~') return name;
    const char* home = std::getenv("HOME");
    if (home == nullptr) return name;
    return std::string(home) + name.substr(1);
}

std::filesystem::path resolve_script_path(const std::string& name) {
    std::filesystem::path path(expand_home(name));
    std::error_code error;
    // An existing directory is a valid --check target; never append ".loom"
    // to it just because its name has no extension.
    if (std::filesystem::is_directory(path, error)) return path;
    if (!path.has_extension()) path += ".loom";
    return path;
}

std::string load_source(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        throw RuntimeErrorLoomwright("Cannot read script " + path.string() + ": " +
                                  std::string(std::strerror(errno)));
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    return buffer.str();
}

/// Drop the " at L:C" trailer `parse()` appends, so the excerpt header can
/// report the location once.
std::string parse_error_message(const ParseError& error) {
    std::string message = error.what();
    if (error.line <= 0) return message;
    const std::string suffix = " at " + std::to_string(error.line) + ":" + std::to_string(error.col);
    if (message.ends_with(suffix)) message.resize(message.size() - suffix.size());
    return message;
}

/// Print each diagnostic as `path:line:col`, the offending line and a caret.
void print_diagnostics(const std::filesystem::path& path, std::string_view source,
                       const std::vector<Diagnostic>& diagnostics, bool skip_ok) {
    for (const auto& diagnostic : diagnostics) {
        if (skip_ok && diagnostic.level == "ok") continue;
        std::cout << format_diagnostic(source, path.string(), diagnostic) << "\n";
    }
}

/// Read and parse a script, printing an excerpt for parse errors. I/O failures
/// print the usual `loomwright:` message. Returns false when either fails.
bool load_for_command(const std::filesystem::path& path, std::string& source, Script& script) {
    try {
        source = load_source(path);
    } catch (const std::exception& error) {
        std::cerr << kMarker << error.what() << "\n";
        return false;
    }
    try {
        script = parse(source, path.string());
    } catch (const ParseError& error) {
        const Diagnostic diagnostic{"error", parse_error_message(error), error.line, error.col};
        std::cerr << format_diagnostic(source, path.string(), diagnostic) << "\n";
        return false;
    }
    return true;
}

std::string init_template(const std::string& name) {
    return "loom \"" + name + "\" {\n"
           "    option input = \"evdev\"\n"
           "    option output = \"auto\"\n"
           "    option panic = \"PAUSE\"\n"
           "\n"
           "    when key F8 goes down {\n"
           "        log \"F8 pressed\"\n"
           "    }\n"
           "\n"
           "    when key F8 goes up {\n"
           "        log \"F8 released\"\n"
           "    }\n"
           "}\n";
}

int command_init(const std::string& name, bool force) {
    const std::filesystem::path path = resolve_script_path(name);
    std::string clean_name = path.stem().string();
    std::string escaped;
    for (char c : clean_name) {
        if (c == '\\' || c == '"') escaped.push_back('\\');
        escaped.push_back(c);
    }

    if (path.has_parent_path()) {
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        if (error) {
            std::cerr << kMarker << "cannot create " << path.parent_path().string() << ": " << error.message()
                      << "\n";
            return 2;
        }
    }
    std::error_code exists_error;
    const bool exists = std::filesystem::exists(path, exists_error);
    if (exists && !force) {
        std::cerr << "Refusing to overwrite " << path.string() << ". Use --force to replace it.\n";
        return 2;
    }
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        std::cerr << kMarker << "cannot write " << path.string() << ": " << std::strerror(errno) << "\n";
        return 2;
    }
    stream << init_template(escaped);
    stream.close();
    if (!stream) {
        std::error_code remove_error;
        std::filesystem::remove(path, remove_error);
        std::cerr << kMarker << "failed while writing " << path.string() << "\n";
        return 2;
    }
    std::cout << "Created " << path.string() << "\n";
    std::cout << "Next: loomwright --check " << path.string() << " && loomwright --run " << path.string() << "\n";
    return 0;
}

enum class CheckResult { Ok, Failed };

CheckResult check_one_script(const std::filesystem::path& path) {
    std::string source;
    Script script;
    if (!load_for_command(path, source, script)) return CheckResult::Failed;

    bool has_error = false;
    const std::vector<Diagnostic> diagnostics = check_script(script);
    print_diagnostics(path, source, diagnostics, false);
    for (const auto& diagnostic : diagnostics) {
        if (diagnostic.level == "error") has_error = true;
    }
    if (has_error) return CheckResult::Failed;
    std::cout << "OK: " << path.string() << " (" << script.name << ")\n";
    return CheckResult::Ok;
}

/// Check every .loom file directly inside `directory`, in lexicographic order.
/// Subdirectories are intentionally ignored.
int check_directory(const std::filesystem::path& directory) {
    std::vector<std::filesystem::path> scripts;
    try {
        for (const auto& entry : std::filesystem::directory_iterator(directory)) {
            std::error_code type_error;
            if (!entry.is_regular_file(type_error)) {
                if (type_error) {
                    std::cerr << kMarker << "cannot inspect " << entry.path().string() << ": "
                              << type_error.message() << "\n";
                    return 2;
                }
                continue;
            }
            if (entry.path().filename().string().ends_with(".loom")) scripts.push_back(entry.path());
        }
    } catch (const std::filesystem::filesystem_error& error) {
        std::cerr << kMarker << "cannot read directory " << directory.string() << ": " << error.what() << "\n";
        return 2;
    }
    std::sort(scripts.begin(), scripts.end(),
              [](const std::filesystem::path& left, const std::filesystem::path& right) {
                  return left.string() < right.string();
              });
    if (scripts.empty()) {
        std::cerr << kMarker << "no .loom scripts found in directory " << directory.string() << "\n";
        return 2;
    }

    size_t ok = 0;
    for (const auto& script : scripts) {
        if (check_one_script(script) == CheckResult::Ok) ++ok;
    }
    const size_t failed = scripts.size() - ok;
    std::cout << "Checked " << scripts.size() << " script(s): " << ok << " ok, " << failed
              << " with errors.\n";
    return failed == 0 ? 0 : 2;
}

int command_check(const std::filesystem::path& path) {
    std::error_code error;
    if (std::filesystem::is_directory(path, error)) return check_directory(path);
    return check_one_script(path) == CheckResult::Ok ? 0 : 2;
}

/// Print a static runtime plan for one script. The check runs first so parse
/// and checker diagnostics keep the usual excerpt form; the plan itself only
/// reads the parsed AST.
int command_plan(const std::filesystem::path& path) {
    std::error_code error;
    if (std::filesystem::is_directory(path, error)) {
        std::cerr << kMarker << "--plan takes one script, not a directory: " << path.string()
                  << " (use --check for directory scans)\n";
        return 2;
    }

    std::string source;
    Script script;
    if (!load_for_command(path, source, script)) return 2;

    bool has_error = false;
    const std::vector<Diagnostic> diagnostics = check_script(script);
    for (const auto& diagnostic : diagnostics) {
        if (diagnostic.level == "ok") continue;
        std::cout << format_diagnostic(source, path.string(), diagnostic) << "\n";
        if (diagnostic.level == "error") has_error = true;
    }
    if (has_error) return 2;

    std::cout << format_plan(script);
    return 0;
}

int command_run(const std::filesystem::path& path, const CliArgs& args) {
    std::string source;
    Script script;
    if (!load_for_command(path, source, script)) return 2;

    bool has_error = false;
    const std::vector<Diagnostic> diagnostics = check_script(script);
    print_diagnostics(path, source, diagnostics, true);
    for (const auto& diagnostic : diagnostics) {
        if (diagnostic.level == "error") has_error = true;
    }
    if (has_error) {
        std::cerr << "Refusing to run: fix the errors above.\n";
        return 2;
    }

    Runtime::Options options;
    options.dry_run = args.dry_run;
    options.verbose = args.verbose;
    options.shared_input = args.input_mode != "direct";
    if (args.input_device) options.input_device = *args.input_device;
    if (args.output_backend) options.output_backend = *args.output_backend;
    if (args.screen_size) options.screen_size = *args.screen_size;

    Runtime runtime(std::move(script), options);
    try {
        Task task = runtime.run();
        runtime.scheduler().spawn(std::move(task));
        runtime.scheduler().run();
        if (runtime.failure()) std::rethrow_exception(runtime.failure());
    } catch (const std::exception& error) {
        std::cerr << kMarker << error.what() << "\n";
        return 1;
    }

    if (runtime.interrupted()) {
        std::cout << "\n[loomwright] Interrupted.\n";
        return 0;
    }
    return 0;
}

int command_devices() {
    const auto paths = list_input_devices();
    if (paths.empty()) {
        std::cout << "No /dev/input/event* devices found.\n";
        return 0;
    }
    for (const auto& path : paths) {
        auto device = InputDevice::open(path);
        if (!device) {
            std::cout << path << ": no read permission (or device disappeared)\n";
            continue;
        }
        const char* kind = device->is_keyboard_device() ? "keyboard"
                           : device->is_mouse()        ? "mouse"
                                                       : "other input";
        std::cout << path << ": " << device->name() << " — " << kind << "\n";
    }
    return 0;
}

int command_broker() {
    std::optional<BrokerStatus> status;
    try {
        status = read_broker_status();
    } catch (const std::exception& error) {
        std::cerr << kMarker << error.what() << "\n";
        return 2;
    }
    if (!status) {
        std::cout << "Input broker is not running (starts on demand).\n";
        return 0;
    }
    std::cout << format_broker_status(*status);
    return 0;
}

std::string boolean_text(bool value) { return value ? "true" : "false"; }

int command_doctor() {
    std::cout << "Loomwright " << version_string() << " — Linux desktop automation diagnostics\n";
    const char* session = std::getenv("XDG_SESSION_TYPE");
    std::cout << "Session: " << (session != nullptr ? session : "unknown")
              << " | DISPLAY=" << boolean_text(std::getenv("DISPLAY") != nullptr)
              << " | WAYLAND_DISPLAY=" << boolean_text(std::getenv("WAYLAND_DISPLAY") != nullptr) << "\n";

    const auto bounds = detect_screen_size();
    std::cout << "Desktop bounds (best effort): " << bounds.first << "x" << bounds.second << "\n";

    int accessible = 0;
    for (const auto& path : list_input_devices()) {
        if (InputDevice::open(path)) ++accessible;
    }
    std::cout << "evdev input: " << accessible << " accessible event device(s)\n";
    std::cout << "Shared input broker: " << (input_broker_running() ? "running" : "not running (starts on demand)") << "\n";

    const std::string ydotool = which("ydotool");
    const std::string ydotoold = which("ydotoold");
    std::cout << "ydotool: " << (ydotool.empty() ? "not found" : ydotool) << "\n";
    std::cout << "ydotoold: " << (ydotoold.empty() ? "not found" : ydotoold) << "\n";
    if (!ydotool.empty() && ydotoold.empty()) {
        std::cout << "  note: the ydotool client expects a running ydotoold daemon (which may be provided by a "
                     "system service).\n";
    }
    const bool uinput_ready = ::access("/dev/uinput", W_OK) == 0;
    std::cout << "/dev/uinput: " << (uinput_ready ? "present and writable" : "missing or not writable") << "\n";
    const PickerBackend picker =
        choose_picker_backend(session, std::getenv("WAYLAND_DISPLAY"), std::getenv("DISPLAY"),
                              wayland_picker_available());
    std::cout << "Mouse picker: "
              << (picker == PickerBackend::Wayland   ? "native Wayland (WAYLAND_DISPLAY, GTK3)"
                  : picker == PickerBackend::X11     ? "X11/XWayland (DISPLAY)"
                                                     : "unavailable — set DISPLAY or WAYLAND_DISPLAY")
              << "\n";
    const bool wayland_session =
        (session != nullptr && std::string(session) == "wayland") ||
        (session == nullptr && std::getenv("WAYLAND_DISPLAY") != nullptr && std::getenv("WAYLAND_DISPLAY")[0] != '\0');
    const std::string native_toplevel =
        !wayland_session ? "not in a Wayland session"
        : wayland_active_window_available() ? "native Wayland toplevel protocol"
                                           : "no native Wayland toplevel protocol";
    const std::string xdotool_path = which("xdotool");
    const std::string kdotool_path = which("kdotool");
    std::cout << "Active window sources: " << native_toplevel << "; xdotool: "
              << (xdotool_path.empty() ? "not found" : xdotool_path) << "; kdotool: "
              << (kdotool_path.empty() ? "not found" : kdotool_path) << "\n";
    std::cout << "X11: " << (std::getenv("DISPLAY") != nullptr ? "available (loomwright --get-mouse-pos)"
                                                               : "MISSING — set DISPLAY for loomwright --get-mouse-pos")
              << "\n";

    const auto tools = available_screenshot_tools();
    std::cout << "screenshot tools (picker): ";
    if (tools.empty()) {
        std::cout << "NONE — install spectacle, grim, gnome-screenshot, scrot, or ImageMagick import\n";
    } else {
        for (size_t index = 0; index < tools.size(); ++index) {
            if (index > 0) std::cout << ", ";
            std::cout << tools[index];
        }
        std::cout << "\n";
    }
    std::cout << "wl-copy / wl-paste: " << boolean_text(!which("wl-copy").empty()) << " / "
              << boolean_text(!which("wl-paste").empty()) << "\n";
    if (accessible == 0) {
        std::cout << "Input note: Loomwright needs permission to read a keyboard from /dev/input/event*. See "
                     "README.md → Wayland and Xwayland setup.\n";
    }
    return 0;
}

int command_get_mouse_pos(const CliArgs& args, const PickerFunction& picker) {
    std::optional<std::pair<int, int>> position;
    try {
        position = picker ? picker(args.verbose) : pick_mouse_position(args.verbose);
    } catch (const PickerError& error) {
        std::cerr << kMarker << error.what() << "\n";
        return 2;
    }
    if (!position) {
        std::cerr << kMarker << "mouse position pick cancelled.\n";
        return 130;
    }
    std::cout << format_coordinates(position->first, position->second) << "\n";
    return 0;
}

int command_list_api() {
    for (const auto& group : api_reference()) {
        std::cout << group.first << ": ";
        for (size_t index = 0; index < group.second.size(); ++index) {
            if (index > 0) std::cout << ", ";
            std::cout << group.second[index];
        }
        std::cout << "\n";
    }
    return 0;
}

}  // namespace

const char* version_string() { return LOOMWRIGHT_VERSION; }

std::string usage_text() {
    return "usage: loomwright [-h] [--init SCRIPT | --check PATH | --plan PATH | --run PATH | --docs [TOPIC] |\n"
           "               --devices | --broker | --screen | --get-mouse-pos | --list-api | --doctor]\n"
           "               [--force] [--dry-run] [--input-device EVENT_PATH]\n"
           "               [--input-mode {auto,direct,broker}]\n"
           "               [--output-backend {auto,ydotool,uinput}] [--screen-size WIDTHxHEIGHT] [--verbose]\n"
           "               [--version] [script]\n"
           "\n"
           "PATH for --check may be a .loom file or a directory. A directory is\n"
           "scanned non-recursively for *.loom files in lexicographic order.\n"
           "PATH for --plan is one script; it never opens input devices or starts\n"
           "the runtime.\n";
}

std::string help_text() {
    return usage_text() +
           "\nBuild and run Linux desktop automation scripts in the Loomwright language.\n"
           "\n"
           "positional arguments:\n"
           "  script                script path (shorthand for --run PATH)\n"
           "\n"
           "options:\n"
           "  -h, --help            show this help message and exit\n"
           "  --init SCRIPT         create a starter .loom script\n"
           "  --check PATH          parse and statically check a file or directory (non-recursive)\n"
           "  --plan PATH           print a static runtime plan for one script\n"
           "  --run PATH            run a script\n"
           "  --docs [TOPIC]        show language documentation\n"
           "  --devices             list visible input devices and permissions\n"
           "  --broker              list scripts, devices, claimed keys and conflicts\n"
           "  --screen              print the detected desktop size\n"
           "  --get-mouse-pos       pick a pointer position with an on-screen tooltip\n"
           "  --list-api            list built-in API groups\n"
           "  --doctor              inspect input/output prerequisites\n"
           "  --force               overwrite an existing file with --init\n"
           "  --dry-run             log output actions instead of injecting them\n"
           "  --input-device EVENT_PATH\n"
           "                        listen to one /dev/input/eventN keyboard\n"
           "  --input-mode {auto,direct,broker}\n"
           "                        share input by default; direct mode is for standalone runs\n"
           "  --output-backend {auto,ydotool,uinput}\n"
           "                        override the script's output backend\n"
           "  --screen-size WIDTHxHEIGHT\n"
           "                        override detected pointer coordinate bounds\n"
           "  --verbose             print extra runtime details\n"
           "  --version             show the program version and exit\n"
           "\n"
           "Examples: loomwright --init demo | loomwright --check demo.loom | loomwright --plan demo.loom\n"
           "          loomwright --run demo.loom | loomwright --get-mouse-pos\n";
}

CliArgs parse_cli(const std::vector<std::string>& args) {
    CliArgs parsed;
    std::string mode;

    auto note_mode = [&mode](const std::string& flag) {
        if (!mode.empty()) throw CliUsageError("argument " + flag + ": not allowed with argument " + mode);
        mode = flag;
    };

    for (size_t index = 0; index < args.size(); ++index) {
        std::string token = args[index];
        std::string inline_value;
        bool has_inline = false;
        if (token.starts_with("--")) {
            const size_t equals = token.find('=');
            if (equals != std::string::npos) {
                inline_value = token.substr(equals + 1);
                token = token.substr(0, equals);
                has_inline = true;
            }
        }
        auto take_value = [&](const std::string& flag) -> std::string {
            if (has_inline) return inline_value;
            if (index + 1 >= args.size()) {
                throw CliUsageError("argument " + flag + ": expected one argument");
            }
            return args[++index];
        };

        if (token == "-h" || token == "--help") {
            parsed.help = true;
        } else if (token == "--version") {
            parsed.version = true;
        } else if (token == "--init") {
            note_mode(token);
            parsed.init = take_value(token);
        } else if (token == "--check") {
            note_mode(token);
            parsed.check = take_value(token);
        } else if (token == "--plan") {
            note_mode(token);
            parsed.plan = take_value(token);
        } else if (token == "--run") {
            note_mode(token);
            parsed.run = take_value(token);
        } else if (token == "--docs") {
            note_mode(token);
            if (has_inline) {
                parsed.docs = inline_value;
            } else if (index + 1 < args.size() && !args[index + 1].starts_with("-")) {
                parsed.docs = args[++index];
            } else {
                parsed.docs = "all";
            }
        } else if (token == "--devices") {
            note_mode(token);
            parsed.devices = true;
        } else if (token == "--broker") {
            note_mode(token);
            parsed.broker = true;
        } else if (token == "--screen") {
            note_mode(token);
            parsed.screen = true;
        } else if (token == "--get-mouse-pos") {
            note_mode(token);
            parsed.get_mouse_pos = true;
        } else if (token == "--list-api") {
            note_mode(token);
            parsed.list_api = true;
        } else if (token == "--doctor") {
            note_mode(token);
            parsed.doctor = true;
        } else if (token == "--force") {
            parsed.force = true;
        } else if (token == "--dry-run") {
            parsed.dry_run = true;
        } else if (token == "--verbose") {
            parsed.verbose = true;
        } else if (token == "--input-device") {
            parsed.input_device = take_value(token);
        } else if (token == "--input-mode") {
            const std::string value = take_value(token);
            if (value != "auto" && value != "direct" && value != "broker") {
                throw CliUsageError("argument --input-mode: invalid choice: " + quote_string(value) +
                                    " (choose from 'auto', 'direct', 'broker')");
            }
            parsed.input_mode = value;
        } else if (token == "--output-backend") {
            const std::string value = take_value(token);
            if (value != "auto" && value != "ydotool" && value != "uinput") {
                throw CliUsageError("argument --output-backend: invalid choice: " + quote_string(value) +
                                    " (choose from 'auto', 'ydotool', 'uinput')");
            }
            parsed.output_backend = value;
        } else if (token == "--screen-size") {
            parsed.screen_size = take_value(token);
        } else if (!token.empty() && token.front() == '-') {
            throw CliUsageError("unrecognized arguments: " + token);
        } else if (parsed.script.has_value()) {
            throw CliUsageError("unrecognized arguments: " + token);
        } else {
            parsed.script = token;
        }
    }
    return parsed;
}

int run_cli(const std::vector<std::string>& args) { return run_cli(args, PickerFunction()); }

int run_cli(const std::vector<std::string>& args, const PickerFunction& picker) {
    CliArgs parsed;
    try {
        parsed = parse_cli(args);
    } catch (const CliUsageError& error) {
        std::cerr << usage_text();
        std::cerr << "loomwright: error: " << error.what() << "\n";
        return 2;
    }

    if (parsed.version) {
        std::cout << "loomwright " << version_string() << "\n";
        return 0;
    }
    if (parsed.help) {
        std::cout << help_text();
        return 0;
    }
    if (parsed.init) return command_init(*parsed.init, parsed.force);
    if (parsed.check) return command_check(resolve_script_path(*parsed.check));
    if (parsed.plan) return command_plan(resolve_script_path(*parsed.plan));
    if (parsed.run) return command_run(resolve_script_path(*parsed.run), parsed);
    if (parsed.docs) {
        std::cout << render_docs(*parsed.docs) << "\n";
        return 0;
    }
    if (parsed.devices) return command_devices();
    if (parsed.broker) return command_broker();
    if (parsed.screen) {
        const auto bounds = detect_screen_size();
        std::cout << bounds.first << "x" << bounds.second << "\n";
        return 0;
    }
    if (parsed.get_mouse_pos) return command_get_mouse_pos(parsed, picker);
    if (parsed.list_api) return command_list_api();
    if (parsed.doctor) return command_doctor();
    if (parsed.script) return command_run(resolve_script_path(*parsed.script), parsed);

    std::cout << help_text();
    return 0;
}

}  // namespace loomwright
