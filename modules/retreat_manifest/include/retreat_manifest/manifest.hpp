// A module's manifest, `modules/retreat_module_<id>/module.json` (port of manifest.rs). The schema is documented in
// Retreat-Modules/CLAUDE.md, "Module manifest (C++)".
#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retreat_manifest/problem.hpp"
#include "retreat_manifest/semver.hpp"

namespace retreat::modules_manifest {

// The newest manifest version this library reads (it reads every version up to it). v2 adds `conflicts`.
inline constexpr std::uint32_t manifest_version = 2;

enum class NetworkRole : std::uint8_t { Server, Client, Both };

enum class Target : std::uint8_t { Native, Wasm };

// "Server", "Client", "Both" / "Native", "Wasm": the names used in messages and reports.
[[nodiscard]] std::string_view name_of(NetworkRole role);
[[nodiscard]] std::string_view name_of(Target target);

// A manifest that passed the shape checks (see `parse_manifest`).
struct Manifest {
    // The module's folder and CMake target, `retreat_module_<id>`.
    std::string package_name{};
    std::string id{};
    std::string display_name{};
    std::string summary{};
    // The qualified call a game makes to add the module: `retreat::modules_<id>::install_<id>`.
    std::string plugin{};
    std::vector<std::string> commands{};
    std::vector<std::string> actions{};
    std::vector<std::string> requires_capabilities{};
    VersionReq engine_api{};
    std::vector<Target> targets{};
    std::optional<NetworkRole> network_role{};
    // Modules this one must never be selected with (empty before manifest v2).
    std::vector<std::string> conflicts{};

    bool operator==(const Manifest&) const = default;
};

// `[a-z][a-z0-9_]*`
[[nodiscard]] bool is_snake_id(std::string_view text);
// `area.verb`, both parts `[a-z][a-z0-9_]*`.
[[nodiscard]] bool is_command_id(std::string_view text);

// Parses the text of the `module.json` in the folder `folder_name` and checks its shape (keys, types, formats, known
// capabilities, role rules). It does not look at the module's source (`check_against_source` does). The error holds
// every problem found, never empty.
[[nodiscard]] std::expected<Manifest, std::vector<Problem>> parse_manifest(std::string_view folder_name,
                                                                           std::string_view json_text);

}  // namespace retreat::modules_manifest
