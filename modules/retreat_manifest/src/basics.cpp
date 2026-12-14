#include <algorithm>
#include <format>

#include "retreat_manifest/capabilities.hpp"
#include "retreat_manifest/problem.hpp"

namespace retreat::modules_manifest {

std::string to_text(const Problem& problem) {
    return std::format("module `{}`: {}", problem.module, problem.message);
}

bool is_capability(std::string_view name) {
    return std::ranges::find(capabilities, name) != capabilities.end();
}

}  // namespace retreat::modules_manifest
