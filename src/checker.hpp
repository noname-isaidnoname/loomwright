#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "ast.hpp"

namespace loomwright {

struct Diagnostic {
    std::string level;  // "error" | "warning" | "ok"
    std::string message;
    int line = 0;    // 0 means "no line"
    int column = 0;  // 0 means "no column"

    std::string to_string() const;
};

/// Render one diagnostic with a source excerpt and a caret under its column.
/// `source` is the whole script; a line outside the source (or line 0) falls
/// back to `path + ": " + diagnostic.to_string()` without an excerpt.
std::string format_diagnostic(std::string_view source, std::string_view path, const Diagnostic& diagnostic);

/// Static checks: option values, key names, timer intervals, hold-token balance
/// and /dev/uinput availability. Never opens input devices.
std::vector<Diagnostic> check_script(const Script& script);

}  // namespace loomwright
