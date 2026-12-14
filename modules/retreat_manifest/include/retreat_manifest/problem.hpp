// One thing wrong with a module or a selection of modules (port of retreat_manifest/src/problem.rs).
#pragma once

#include <string>

namespace retreat::modules_manifest {

// `module` is the module id or folder name it concerns; `message` says what is wrong and what to do.
struct Problem {
    std::string module;
    std::string message;

    bool operator==(const Problem&) const = default;
};

// "module `<module>`: <message>", the form every tool prints.
[[nodiscard]] std::string to_text(const Problem& problem);

}  // namespace retreat::modules_manifest
