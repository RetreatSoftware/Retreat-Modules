// Reads every module of a Retreat-Modules checkout from disk and validates it (port of workspace.rs). Native only.
//
// Layout: `<root>/modules/retreat_module_<id>/{module.json, CMakeLists.txt, include/, src/, tests/}`. A folder with
// only module.json is a module whose C++ port does not exist yet: its manifest is checked, its source is not. The
// contract and library folders (`contract_crates`, `library_crates`) are not modules; only their dependencies are
// checked.
#pragma once

#include <filesystem>
#include <vector>

#include "retreat_manifest/manifest.hpp"
#include "retreat_manifest/problem.hpp"

namespace retreat::modules_manifest {

struct LoadedModule {
    std::filesystem::path directory{};
    Manifest manifest{};
    // False while the module is only its module.json: a game cannot build with it yet.
    bool has_library = false;
};

struct WorkspaceReport {
    std::vector<LoadedModule> modules;
    std::vector<Problem> problems;
};

// Validates every `modules/retreat_module_*` folder under `root`, sorted by name, plus uniqueness across them.
// Missing files are problems, never exceptions.
[[nodiscard]] WorkspaceReport validate_workspace(const std::filesystem::path& root);

}  // namespace retreat::modules_manifest
