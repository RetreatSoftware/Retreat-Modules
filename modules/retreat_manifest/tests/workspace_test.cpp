// Replaces crates/retreat_manifest/tests/manifest/real_modules.rs. This is the manifest check of the C++ build (the
// Rust `check_manifests` gate): it fails when any module.json of this repository is wrong or disagrees with its
// module's source. Native only: it reads the repository.
#include "retreat_manifest/workspace.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>

#include "retreat_manifest/dependencies.hpp"

namespace retreat::modules_manifest {
namespace {

namespace fs = std::filesystem;

std::string text_of(const std::vector<Problem>& problems) {
    std::string text;
    for (const Problem& problem : problems) {
        text += to_text(problem) + "\n";
    }
    return text;
}

// The folders the cases below run on, listed when the test program starts (a directory listing, no source read).
std::vector<std::string> real_module_names() {
    std::vector<Problem> problems;
    std::vector<std::string> names;
    for (const fs::path& folder : module_folders(RETREAT_MODULES_ROOT, problems)) {
        names.push_back(folder.filename().string());
    }
    return names;
}

std::vector<std::string> shared_library_names() {
    std::vector<std::string> names;
    for (const std::string_view name : contract_crates()) {
        names.emplace_back(name);
    }
    for (const std::string_view name : library_crates()) {
        names.emplace_back(name);
    }
    return names;
}

// Every module folder of this repository on its own: its manifest, and its source when it has a library. (A whole
// workspace check reads every source file, seconds in a debug build; one module takes a few milliseconds.)
class RealModuleFolder : public testing::TestWithParam<std::string> {};

TEST_P(RealModuleFolder, IsValidAndAgreesWithItsSource) {
    WorkspaceReport report;
    validate_module_folder(fs::path(RETREAT_MODULES_ROOT) / "modules" / GetParam(), report);
    EXPECT_TRUE(report.problems.empty()) << text_of(report.problems);
    EXPECT_EQ(report.modules.size(), 1U) << GetParam() << " has no readable module.json";
}

INSTANTIATE_TEST_SUITE_P(Modules, RealModuleFolder, testing::ValuesIn(real_module_names()));

// The contract and library folders stay below the modules.
class RealSharedLibrary : public testing::TestWithParam<std::string> {};

TEST_P(RealSharedLibrary, KeepsToItsDependencies) {
    std::vector<Problem> problems;
    validate_shared_library(RETREAT_MODULES_ROOT, GetParam(), problems);
    EXPECT_TRUE(problems.empty()) << text_of(problems);
}

INSTANTIATE_TEST_SUITE_P(Libraries, RealSharedLibrary, testing::ValuesIn(shared_library_names()));

// Ids, commands and actions are unique across the repository's modules, and there are as many as expected.
TEST(RealModules, NoIdCommandOrActionIsUsedTwiceAndNoModuleIsMissing) {
    const WorkspaceReport report = load_manifests(RETREAT_MODULES_ROOT);
    EXPECT_TRUE(report.problems.empty()) << text_of(report.problems);
    EXPECT_GE(report.modules.size(), 55U);
}

// Modules known to do the same job must declare it, so the resolver refuses selecting both.
TEST(RealModules, ModulesThatDoTheSameJobDeclareAConflict) {
    const WorkspaceReport report = load_manifests(RETREAT_MODULES_ROOT);
    const auto conflicts = [&report](const std::string& one, const std::string& other) {
        const auto found = std::ranges::find_if(
            report.modules, [&one](const LoadedModule& module) { return module.manifest.id == one; });
        return found != report.modules.end() &&
               std::ranges::find(found->manifest.conflicts, other) != found->manifest.conflicts.end();
    };
    for (const auto& [one, other] : {std::pair<std::string, std::string>{"grid_inventory", "inventory"},
                                     {"crawler_health", "health"},
                                     {"player_spawn", "players"}}) {
        EXPECT_TRUE(conflicts(one, other) || conflicts(other, one)) << one << " and " << other;
    }
}

// No module of this repository has a library yet, so the whole source check runs on a made-up checkout.
TEST(Workspace, APortedModuleHasItsSourceAndDependenciesChecked) {
    const fs::path root = fs::temp_directory_path() / "retreat_manifest_workspace_test";
    fs::remove_all(root);
    const fs::path module = root / "modules" / "retreat_module_demo";
    fs::create_directories(module / "src");
    fs::create_directories(root / "modules" / u8"retreat_module_\u65e5");
    std::ofstream(module / "module.json")
        << R"({"manifest_version": 1, "id": "demo", "display_name": "D", "summary": "S",
               "plugin": "retreat::modules_demo::install_demo", "commands": ["demo.go"], "requires": [],
               "engine_api": "0.1", "targets": ["native"]})";
    std::ofstream(module / "CMakeLists.txt") << "target_link_libraries(retreat_module_demo PUBLIC retreat_engine_api)";
    std::ofstream(module / "src" / "demo.cpp")
        << "#include <glm/glm.hpp>\nvoid install_demo(App& app) { register_command(app, \"demo.stop\", \"\", &f); }";
    const WorkspaceReport report = validate_workspace(root);
    fs::remove_all(root);
    std::string problems;
    for (const Problem& problem : report.problems) {
        problems += to_text(problem) + "\n";
    }
    ASSERT_EQ(report.modules.size(), 1U) << problems;
    EXPECT_TRUE(report.modules[0].has_library);
    // The glm include, the command listed but not registered, the one registered but not listed, and the other folder.
    EXPECT_EQ(report.problems.size(), 4U) << problems;
}

// The engine's client and server are for a module's tests (health over the network), never for the module.
TEST(Workspace, OnlyTestsMayUseTheNetworkHarness) {
    const std::string cmake =
        "target_link_libraries(demo PUBLIC retreat_engine_netcore)\n"
        "target_link_libraries(demo_test PRIVATE retreat_engine_netcore)";
    EXPECT_EQ(check_link_libraries("demo", cmake, module_dependencies()).size(), 1U);
    EXPECT_EQ(check_includes("demo", "#include \"retreat_engine_netcore/harness.hpp\"", module_dependencies()).size(),
              1U);
}

TEST(RealModules, AWrongRootIsAPlainError) {
    const WorkspaceReport report = validate_workspace("/definitely/not/here");
    ASSERT_EQ(report.problems.size(), 1U);
    EXPECT_NE(report.problems[0].message.find("Retreat-Modules checkout root"), std::string::npos);
}

}  // namespace
}  // namespace retreat::modules_manifest
