// Reads every module of a Retreat-Modules checkout from disk and validates it (port of workspace.rs). Native only.
//
// Layout: `<root>/modules/retreat_module_<id>/{module.json, CMakeLists.txt, include/, src/, tests/}`. A folder with
// only module.json is a module whose C++ port does not exist yet: its manifest is checked, its source is not. The
// contract and library folders (`contract_crates`, `library_crates`) are not modules; only their dependencies are
// checked.
#pragma once

#include <filesystem>
#include <string_view>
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

// The same check in parts, so a test can run each module on its own (a whole-workspace check reads every source file
// and takes seconds in a debug build). `validate_workspace` is exactly these, in this order.
// The folders `modules/retreat_module_*` under `root`, sorted; a problem when `root` is not a checkout.
[[nodiscard]] std::vector<std::filesystem::path> module_folders(const std::filesystem::path& root,
                                                                std::vector<Problem>& problems);
// One module folder: its manifest and, when it has a library, its source and dependencies; appended to `report`.
void validate_module_folder(const std::filesystem::path& directory, WorkspaceReport& report);
// The contract and library folders (not modules): their dependencies; one by name, or all.
void validate_shared_library(const std::filesystem::path& root, std::string_view name, std::vector<Problem>& problems);
void validate_shared_libraries(const std::filesystem::path& root, std::vector<Problem>& problems);
// Ids, commands and actions are unique across `report.modules`; the duplicates are appended to `report.problems`.
void check_uniqueness(WorkspaceReport& report);
// Only the manifests (`module.json`) of every module, no source: for tests that need the manifests, not the source.
[[nodiscard]] WorkspaceReport load_manifests(const std::filesystem::path& root);

}  // namespace retreat::modules_manifest
