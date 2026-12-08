#include "plan.hpp"

#include <array>
#include <cctype>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "value.hpp"

namespace loomwright {
namespace {

std::string lower_ascii(std::string text) {
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

std::string join(const std::vector<std::string>& parts, std::string_view separator) {
    std::string out;
    for (const auto& part : parts) {
        if (!out.empty()) out += separator;
        out += part;
    }
    return out;
}

std::string join(const std::set<std::string>& parts, std::string_view separator) {
    return join(std::vector<std::string>(parts.begin(), parts.end()), separator);
}

/// Format a duration held in seconds (the parser stores every unit in
/// seconds). Whole seconds lose the ".0" so "2s" reads better than "2.0s".
std::string seconds_text(double value) {
    std::string text = format_float(value);
    if (text.ends_with(".0")) text.resize(text.size() - 2);
    return text + "s";
}

const Value* option_value(const Script& script, const std::string& name) {
    return script.option(name);
}

bool value_is_true(const Value& value) {
    if (value.type == Value::Type::Bool) return value.boolean;
    if (value.type == Value::Type::Int) return value.integer != 0;
    return false;
}

std::string backend_name(const Script& script) {
    if (const Value* output = option_value(script, "output")) return output->to_string();
    return "auto";
}

struct HoldToken {
    int holds = 0;
    int frees = 0;
};

struct Facts {
    std::set<std::string> consumed_keys;
    std::set<std::string> mouse_buttons;
    std::map<std::string, HoldToken> hold_tokens;
    bool pointer_motion = false;
    bool key_output = false;
    int launch_actions = 0;
};

void collect_nodes(const std::vector<Node>& nodes, bool record_consume, Facts& facts) {
    for (const auto& node : nodes) {
        switch (node.stmt) {
            case StmtKind::Cursor:
            case StmtKind::Scroll:
                facts.pointer_motion = true;
                break;
            case StmtKind::Key:
            case StmtKind::Type:
            case StmtKind::Send:
                facts.key_output = true;
                break;
            case StmtKind::Launch:
                ++facts.launch_actions;
                break;
            case StmtKind::Consume:
                if (record_consume) facts.consumed_keys.insert(node.a);
                break;
            case StmtKind::Mouse: {
                facts.mouse_buttons.insert(node.a);
                if (node.c.empty() || (node.b != "hold" && node.b != "free")) break;
                HoldToken& token = facts.hold_tokens[node.c];
                if (node.b == "hold") ++token.holds;
                else ++token.frees;
                break;
            }
            default:
                break;
        }
        collect_nodes(node.body, record_consume, facts);
        collect_nodes(node.otherwise, record_consume, facts);
    }
}

/// One `when` block as a short phrase: kind, target, edge and interval.
std::string event_summary(const Node& event) {
    if (event.event_kind == "app") return "app starts (startup event)";
    if (event.event_kind == "timer") return "timer every " + seconds_text(event.interval);
    if (event.event_kind == "gui") {
        if (event.edge == "close") return "gui window closes (GUI close event)";
        return "gui " + event.event_key + " clicked";
    }
    if (event.event_kind == "key") {
        const std::string chord =
            event.chord_parts.empty() ? event.event_key : join(event.chord_parts, "+");
        if (event.edge == "held") return "key " + chord + " stays held every " + seconds_text(event.interval);
        return "key " + chord + " goes " + event.edge;
    }
    if (event.event_kind == "mouse") {
        if (event.edge == "held") {
            return "mouse " + event.event_key + " stays held every " + seconds_text(event.interval);
        }
        return "mouse " + event.event_key + " goes " + event.edge;
    }
    return event.event_kind;
}

std::string option_note(const std::string& key, const Value& value) {
    if (key == "input") return " (shared input broker by default; --input-mode direct bypasses it)";
    if (key == "allow_launch") {
        return value_is_true(value) ? " (launch actions are allowed)" : " (launch actions are denied)";
    }
    if (key == "panic" && lower_ascii(value.to_string()) == "none") return " (panic key disabled)";
    return {};
}

void write_options(std::ostringstream& out, const Script& script) {
    out << "\nOptions\n";
    std::set<std::string> declared;
    for (const auto& [key, value] : script.options) {
        declared.insert(key);
        out << "  " << key << ": " << value.repr() << option_note(key, value) << "\n";
    }

    struct DefaultOption {
        const char* name;
        Value value;
    };
    const std::array<DefaultOption, 6> defaults = {{
        {"input", Value::of_str("auto")},
        {"output", Value::of_str("auto")},
        {"compositor", Value::of_str("auto")},
        {"panic", Value::of_str("PAUSE")},
        {"screen", Value::of_str("auto")},
        {"allow_launch", Value::of_bool(false)},
    }};
    for (const auto& entry : defaults) {
        if (declared.contains(entry.name)) continue;
        out << "  " << entry.name << ": " << entry.value.repr()
            << option_note(entry.name, entry.value) << "\n";
    }
}

void write_events(std::ostringstream& out, const Script& script) {
    out << "\nEvents (" << script.events.size() << ")\n";
    if (script.events.empty()) {
        out << "  none\n";
        return;
    }
    for (const auto& event : script.events) {
        out << "  line " << event.line << ": " << event_summary(event) << "\n";
    }
}

void write_input(std::ostringstream& out, const Script& script, const Facts& facts) {
    out << "\nInput\n";
    out << "  consumed keys: "
        << (facts.consumed_keys.empty() ? std::string("none") : join(facts.consumed_keys, ", ")) << "\n";

    std::vector<std::string> remaps;
    for (const auto& remap : script.remaps) remaps.push_back(remap.source + " -> " + remap.target);
    out << "  remaps: " << (remaps.empty() ? std::string("none") : join(remaps, ", ")) << "\n";

    out << "  mouse buttons: "
        << (facts.mouse_buttons.empty() ? std::string("none") : join(facts.mouse_buttons, ", ")) << "\n";

    std::vector<std::string> tokens;
    for (const auto& [token, counts] : facts.hold_tokens) {
        tokens.push_back(token + " (" + std::to_string(counts.holds) + (counts.holds == 1 ? " hold" : " holds") +
                          ", " + std::to_string(counts.frees) + (counts.frees == 1 ? " free" : " frees") + ")");
    }
    out << "  hold tokens: " << (tokens.empty() ? std::string("none") : join(tokens, ", ")) << "\n";
}

void write_output(std::ostringstream& out, const Script& script, const Facts& facts) {
    const std::string backend = backend_name(script);
    const bool launch_allowed = [&]() {
        const Value* value = option_value(script, "allow_launch");
        return value != nullptr && value_is_true(*value);
    }();

    out << "\nOutput\n";
    out << "  backend: " << quote_string(backend) << "\n";
    out << "  pointer motion: "
        << (facts.pointer_motion ? "yes (cursor/scroll use a uinput pointer)" : "no") << "\n";

    std::string keys;
    if (!facts.key_output) {
        keys = "no";
    } else if (backend == "uinput") {
        keys = "yes (through the uinput backend)";
    } else if (backend == "ydotool") {
        keys = "yes (through ydotool)";
    } else {
        keys = "yes (may use ydotool when auto selects it)";
    }
    out << "  typing/keys: " << keys << "\n";

    out << "  launch actions: ";
    if (facts.launch_actions == 0) {
        out << "none (allow_launch = " << (launch_allowed ? "true" : "false") << ")\n";
    } else {
        out << facts.launch_actions << (facts.launch_actions == 1 ? " action" : " actions");
        if (launch_allowed) out << " (allowed by allow_launch = true)";
        else out << " (denied at runtime; set allow_launch = true)";
        out << "\n";
    }
}

/// A concise label for a GUI event, used in the GUI section's handler list.
std::string gui_handler_label(const Node& event) {
    if (event.edge == "close") return "window closes";
    return event.event_key + " clicked";
}

void write_gui(std::ostringstream& out, const Script& script) {
    out << "\nGUI\n";
    if (script.panels.empty()) {
        out << "  panels: none\n";
    } else {
        for (const auto& panel : script.panels) {
            out << "  panel " << quote_string(panel.title) << " (line " << panel.line << ")\n";
            for (const auto& widget : panel.widgets) {
                switch (widget.kind) {
                    case GuiWidget::Kind::Label:
                        out << "    label " << quote_string(widget.text) << "\n";
                        break;
                    case GuiWidget::Kind::Input:
                        out << "    input " << widget.id << " = " << quote_string(widget.text) << "\n";
                        break;
                    case GuiWidget::Kind::Button:
                        out << "    button " << widget.id << " = " << quote_string(widget.text) << "\n";
                        break;
                }
            }
        }
    }

    std::vector<std::string> handlers;
    for (const auto& event : script.events) {
        if (event.event_kind != "gui") continue;
        handlers.push_back(gui_handler_label(event) + " (line " + std::to_string(event.line) + ")");
    }
    out << "  handlers: " << (handlers.empty() ? std::string("none") : join(handlers, ", ")) << "\n";
}

void write_functions(std::ostringstream& out, const Script& script) {
    out << "\nFunctions\n";
    if (script.functions.empty()) {
        out << "  none\n";
        return;
    }
    for (const auto& function : script.functions) {
        const size_t count = function.params.size();
        out << "  " << function.name << "(" << count << (count == 1 ? " parameter" : " parameters") << ")\n";
    }
}

}  // namespace

std::string format_plan(const Script& script) {
    Facts facts;
    for (const auto& event : script.events) {
        if (event.event_kind == "mouse") facts.mouse_buttons.insert(event.event_key);
        // `consume` is collected from event bodies only, matching the runtime's
        // script-wide scan; a consume inside a function has no runtime effect.
        collect_nodes(event.body, true, facts);
    }
    for (const auto& function : script.functions) collect_nodes(function.body, false, facts);
    if (!script.remaps.empty()) facts.key_output = true;

    std::ostringstream out;
    out << "Loomwright plan: " << script.name << " (" << script.path << ")\n";
    write_options(out, script);
    write_events(out, script);
    write_input(out, script, facts);
    write_output(out, script, facts);
    write_gui(out, script);
    write_functions(out, script);
    return out.str();
}

}  // namespace loomwright
