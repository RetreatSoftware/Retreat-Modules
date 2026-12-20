// The C++ resolver against the Rust one: `migration/reference/modules.json` holds every manifest and 64 resolver plans
// (the Arena and Dungeon-Crawler module sets, each module alone, every module, the error cases) as the frozen Rust
// build produced them. The C++ side reads this repository's module.json files. The one mapped value is `plugin`: the
// Bevy type became the install function. Modules added after the capture are not replayed. Native only.
#include <gtest/gtest.h>

#include <algorithm>
#include <format>
#include <fstream>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "retreat_manifest/workspace.hpp"
#include "retreat_resolver/resolve.hpp"

namespace retreat::modules_resolver {
namespace {

using Json = nlohmann::ordered_json;
using modules_manifest::Manifest;

Json golden() {
    std::ifstream stream(RETREAT_MODULES_ROOT "/migration/reference/modules.json", std::ios::binary);
    return Json::parse(stream, nullptr, false);
}

// The golden's plugin "retreat_module_x::XModulePlugin" as the C++ entry point.
std::string cpp_plugin(const std::string& rust) {
    const std::string crate = rust.substr(0, rust.find("::"));
    const std::string id = crate.substr(std::string_view("retreat_module_").size());
    return std::format("retreat::modules_{}::install_{}", id, id);
}

// The manifests of this repository that the golden knows, in the golden's order (sorted by folder).
std::vector<Manifest> captured_manifests(const Json& reference) {
    // Only the manifests: reading every module's source takes seconds in debug and is the manifest tests' job.
    const modules_manifest::WorkspaceReport report = modules_manifest::load_manifests(RETREAT_MODULES_ROOT);
    std::vector<Manifest> manifests;
    for (const Json& expected : reference.at("manifests")) {
        const auto found =
            std::ranges::find_if(report.modules, [&expected](const modules_manifest::LoadedModule& module) {
                return module.manifest.id == expected.at("id").get<std::string>();
            });
        EXPECT_NE(found, report.modules.end()) << "no module.json for " << expected.at("id");
        if (found != report.modules.end()) {
            manifests.push_back(found->manifest);
        }
    }
    return manifests;
}

Json as_json(const Manifest& module) {
    Json targets = Json::array();
    for (const modules_manifest::Target target : module.targets) {
        targets.push_back(std::string(modules_manifest::name_of(target)));
    }
    Json role = nullptr;
    if (module.network_role) {
        role = std::string(modules_manifest::name_of(*module.network_role));
    }
    return Json{{"package", module.package_name},
                {"id", module.id},
                {"display_name", module.display_name},
                {"summary", module.summary},
                {"plugin", module.plugin},
                {"commands", module.commands},
                {"actions", module.actions},
                {"requires", module.requires_capabilities},
                {"engine_api", module.engine_api.to_text()},
                {"targets", targets},
                {"network_role", role},
                {"conflicts", module.conflicts}};
}

TEST(Golden, EveryModuleJsonMatchesTheRustManifest) {
    const Json reference = golden();
    ASSERT_FALSE(reference.is_discarded());
    // The Rust checker found no problem in the workspace; neither does the C++ one (its per-module checks are the
    // manifest library's RealModuleFolder tests, one case per module).
    EXPECT_EQ(reference.at("workspace_problems").size(), 0U);
    EXPECT_TRUE(modules_manifest::load_manifests(RETREAT_MODULES_ROOT).problems.empty());
    const std::vector<Manifest> manifests = captured_manifests(reference);
    ASSERT_EQ(manifests.size(), reference.at("manifests").size());
    for (std::size_t i = 0; i < manifests.size(); ++i) {
        Json expected = reference.at("manifests")[i];
        expected["plugin"] = cpp_plugin(expected.at("plugin").get<std::string>());
        // Compared as unordered objects: only the values matter.
        EXPECT_EQ(nlohmann::json(as_json(manifests[i])), nlohmann::json(expected)) << manifests[i].id;
    }
}

TEST(Golden, EveryResolverPlanMatchesTheRustResolver) {
    const Json reference = golden();
    ASSERT_FALSE(reference.is_discarded());
    const std::vector<Manifest> manifests = captured_manifests(reference);
    std::vector<std::string> replayed;
    for (const Json& plan : reference.at("plans")) {
        const std::string name = plan.at("name").get<std::string>();
        const auto selection = plan.at("selection").get<std::vector<std::string>>();
        const auto version = modules_manifest::Version::parse(plan.at("engine_version").get<std::string>());
        ASSERT_TRUE(version.has_value()) << name;
        const auto resolved = resolve(selection, manifests, *version);
        Json expected = plan.at("result");
        Json actual;
        if (resolved) {
            for (Json& plugin : expected.at("plugins")) {
                plugin = cpp_plugin(plugin.get<std::string>());
            }
            Json targets = Json::array();
            for (const modules_manifest::Target target : resolved->targets) {
                targets.push_back(std::string(modules_manifest::name_of(target)));
            }
            actual = Json{{"modules", resolved->modules},
                          {"plugins", resolved->plugins},
                          {"capabilities", resolved->capabilities},
                          {"targets", targets},
                          {"networked", resolved->networked}};
        } else {
            Json problems = Json::array();
            for (const modules_manifest::Problem& problem : resolved.error().problems) {
                problems.push_back(modules_manifest::to_text(problem));
            }
            actual = Json{{"problems", problems}};
        }
        EXPECT_EQ(nlohmann::json(actual), nlohmann::json(expected)) << name;
        replayed.push_back(name);
    }
    for (const std::string_view game : {"arena", "dungeon_crawler"}) {
        EXPECT_NE(std::ranges::find(replayed, game), replayed.end()) << game;
    }
}

}  // namespace
}  // namespace retreat::modules_resolver
