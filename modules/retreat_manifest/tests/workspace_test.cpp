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

WorkspaceReport real_report() {
    return validate_workspace(RETREAT_MODULES_ROOT);
}

TEST(RealModules, EveryModuleInThisRepositoryIsValid) {
    const WorkspaceReport report = real_report();
    std::string problems;
    for (const Problem& problem : report.problems) {
        problems += to_text(problem) + "\n";
    }
    EXPECT_TRUE(report.problems.empty()) << problems;
    EXPECT_GE(report.modules.size(), 55U);
}

// Modules known to do the same job must declare it, so the resolver refuses selecting both.
TEST(RealModules, ModulesThatDoTheSameJobDeclareAConflict) {
    const WorkspaceReport report = real_report();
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
    namespace fs = std::filesystem;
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
