#pragma once

#include <string>

#include "ast.hpp"

namespace loomwright {

/// Render a deterministic, human-readable plan for a parsed script.
///
/// The formatter is pure: it reads only the AST, never evaluates expressions,
/// and never touches the filesystem, the environment, input devices, the
/// shared broker, uinput, GTK or the scheduler. Options, events, panels and
/// functions follow declaration order; names collected from nested statements
/// are sorted so the output is stable across runs.
std::string format_plan(const Script& script);

}  // namespace loomwright
