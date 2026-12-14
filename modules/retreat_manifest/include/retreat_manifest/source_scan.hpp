// A small text scanner over a module's C++ source: what the module really registers, so module.json can be checked
// against it without compiling anything (port of source_scan.rs).
//
// Recognized forms (a new form must be added here with a test):
// - `register_command(app, "area.verb", ...)`: the second argument is the command id, a string literal.
// - `register_action(app, InputAction{.id = "name", ...})`: the literal of `.id`.
// - `register_action(app, helper("name", ...))`: no `.id`, so the first string literal.
// - `void install_<id>(...) {`: the module's entry point is defined.
// An id that is not a literal at the call (a constant, a prebuilt InputAction) is reported as unreadable.
// Comments are ignored; string, character and raw string literals are understood.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace retreat::modules_manifest {

struct Registrations {
    // In source order.
    std::vector<std::string> ids;
    // Calls whose id is not a literal.
    std::size_t unreadable = 0;
};

[[nodiscard]] Registrations registered_commands(std::string_view source);
[[nodiscard]] Registrations registered_actions(std::string_view source);
// True when the source defines a function `void <name>(...)`.
[[nodiscard]] bool defines_function(std::string_view source, std::string_view name);
// The source with comments removed (literals untouched); also used by the dependency check.
[[nodiscard]] std::string strip_comments(std::string_view source);

}  // namespace retreat::modules_manifest
