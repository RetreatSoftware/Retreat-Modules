// Checks of one manifest against its module's source, and across modules (port of validate.rs).
#pragma once

#include <span>
#include <string_view>
#include <vector>

#include "retreat_manifest/manifest.hpp"
#include "retreat_manifest/problem.hpp"

namespace retreat::modules_manifest {

// module.json must list exactly the commands and actions the source registers, and the source must define
// `void install_<id>(...)`. `source` is the text of the module's `src/` and `include/` files, concatenated.
[[nodiscard]] std::vector<Problem> check_against_source(const Manifest& manifest, std::string_view source);

// Module ids, command ids and action ids must each be unique across `manifests`. Used over all modules by the
// workspace check and over a selection by the resolver.
[[nodiscard]] std::vector<Problem> find_duplicates(std::span<const Manifest* const> manifests);

}  // namespace retreat::modules_manifest
