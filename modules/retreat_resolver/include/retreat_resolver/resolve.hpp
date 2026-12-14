// The module resolver (port of retreat_resolver): `resolve(selection, manifests, engine_version)` gives a build plan or
// every problem in plain language. Pure. Checked: unknown or repeated ids, duplicate module/command/action ids among
// the selected, `conflicts`, unknown capabilities, incompatible `engine_api` and no common build target.
#pragma once

#include <expected>
#include <span>
#include <string>
#include <vector>

#include "retreat_manifest/manifest.hpp"

namespace retreat::modules_resolver {

// What to build: the selected modules in selection order plus what they add up to.
struct Plan {
    // Module ids, in selection order (a game installs them in this order).
    std::vector<std::string> modules;
    // The entry point of each (`retreat::modules_<id>::install_<id>`), in the same order.
    std::vector<std::string> plugins;
    // Union of the engine capabilities the modules require, sorted.
    std::vector<std::string> capabilities;
    // Targets every selected module supports (never empty), in Native, Wasm order.
    std::vector<modules_manifest::Target> targets;
    // True when any selected module requires `networking`.
    bool networked = false;

    bool operator==(const Plan&) const = default;
};

// Every reason a selection cannot be built.
struct ResolveError {
    std::vector<modules_manifest::Problem> problems;
};

// The problems one per line.
[[nodiscard]] std::string to_text(const ResolveError& error);

[[nodiscard]] std::expected<Plan, ResolveError> resolve(std::span<const std::string> selection,
                                                        std::span<const modules_manifest::Manifest> manifests,
                                                        const modules_manifest::Version& engine_version);

}  // namespace retreat::modules_resolver
