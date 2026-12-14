// Replaces crates/retreat_resolver/tests/resolver/main.rs: manifests built in code.
#include "retreat_resolver/resolve.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

namespace retreat::modules_resolver {
namespace {

using modules_manifest::Manifest;
using modules_manifest::Target;
using Ids = std::vector<std::string>;

Manifest module(const std::string& id, const Ids& commands = {}, const Ids& actions = {}, const Ids& needs = {}) {
    Manifest result;
    result.package_name = "retreat_module_" + id;
    result.id = id;
    result.plugin = "retreat::modules_" + id + "::install_" + id;
    result.commands = commands;
    result.actions = actions;
    result.requires_capabilities = needs;
    result.engine_api = modules_manifest::VersionReq::parse("0.1").value();
    result.targets = {Target::Native, Target::Wasm};
    return result;
}

const modules_manifest::Version engine{.major = 0, .minor = 1, .patch = 0};

std::string error_text(const Ids& selection, const std::vector<Manifest>& all,
                       const modules_manifest::Version& version = engine) {
    const auto plan = resolve(selection, all, version);
    EXPECT_FALSE(plan.has_value()) << "resolve should fail";
    return plan ? std::string{} : to_text(plan.error());
}

bool has(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

TEST(Resolve, AValidSelectionGivesAPlanInSelectionOrder) {
    const std::vector<Manifest> all{module("a", {"a.go"}, {"go"}, {"input", "physics"}),
                                    module("b", {"b.go"}, {}, {"networking", "input"})};
    const auto plan = resolve(Ids{"b", "a"}, all, engine);
    ASSERT_TRUE(plan.has_value());
    EXPECT_EQ(plan->modules, (Ids{"b", "a"}));
    EXPECT_EQ(plan->plugins, (Ids{"retreat::modules_b::install_b", "retreat::modules_a::install_a"}));
    EXPECT_EQ(plan->capabilities, (Ids{"input", "networking", "physics"}));
    EXPECT_EQ(plan->targets, (std::vector{Target::Native, Target::Wasm}));
    EXPECT_TRUE(plan->networked);
}

TEST(Resolve, AnEmptySelectionIsAnEmptyPlan) {
    const auto plan = resolve(Ids{}, std::vector<Manifest>{}, engine);
    ASSERT_TRUE(plan.has_value());
    EXPECT_TRUE(plan->modules.empty());
    EXPECT_FALSE(plan->networked);
}

TEST(Resolve, AnUnknownModuleListsTheAvailableOnes) {
    const std::string text = error_text({"zzz"}, {module("a")});
    EXPECT_TRUE(has(text, "`zzz`") && has(text, "available: a")) << text;
}

TEST(Resolve, AModuleSelectedTwiceIsRejected) {
    EXPECT_TRUE(has(error_text({"a", "a"}, {module("a")}), "selected twice"));
}

TEST(Resolve, DuplicateCommandsActionsAndIdsAreRejected) {
    EXPECT_TRUE(has(error_text({"a", "b"}, {module("a", {"x.go"}), module("b", {"x.go"})}), "command `x.go`"));
    EXPECT_TRUE(
        has(error_text({"a", "b"}, {module("a", {}, {"jump"}), module("b", {}, {"jump"})}), "input action `jump`"));
    EXPECT_TRUE(has(error_text({"a"}, {module("a"), module("a")}), "module id `a`"));
}

TEST(Resolve, AnUnknownCapabilityIsRejected) {
    EXPECT_TRUE(has(error_text({"a"}, {module("a", {}, {}, {"teleport"})}), "`teleport`"));
}

TEST(Resolve, AnIncompatibleEngineApiNamesBothVersions) {
    const std::string text = error_text({"a"}, {module("a")}, {.major = 1, .minor = 0, .patch = 0});
    EXPECT_TRUE(has(text, "^0.1") && has(text, "1.0.0")) << text;
}

TEST(Resolve, ACompatiblePatchReleaseOfTheEngineIsAccepted) {
    EXPECT_TRUE(resolve(Ids{"a"}, std::vector{module("a")}, {.major = 0, .minor = 1, .patch = 7}).has_value());
}

TEST(Resolve, NoCommonTargetIsRejected) {
    Manifest native_only = module("a");
    native_only.targets = {Target::Native};
    Manifest wasm_only = module("b");
    wasm_only.targets = {Target::Wasm};
    EXPECT_TRUE(has(error_text({"a", "b"}, {native_only, wasm_only}), "no build target in common"));
}

TEST(Resolve, EveryProblemIsReportedNotOnlyTheFirst) {
    const std::vector<Manifest> all{module("a", {"x.go"}, {}, {"teleport"}), module("b", {"x.go"})};
    const auto plan = resolve(Ids{"a", "b", "missing"}, all, engine);
    ASSERT_FALSE(plan.has_value());
    EXPECT_GE(plan.error().problems.size(), 3U);
}

TEST(Resolve, ModulesThatConflictAreNeverSelectedTogether) {
    Manifest grid = module("grid_inventory", {"bag.put"});
    grid.conflicts = {"inventory"};
    const std::vector<Manifest> all{grid, module("inventory", {"inventory.use"}), module("menu", {"menu.toggle"})};
    EXPECT_TRUE(has(error_text({"inventory", "menu", "grid_inventory"}, all),
                    "cannot be selected together with `grid_inventory`"));
    EXPECT_TRUE(resolve(Ids{"grid_inventory", "menu"}, all, engine).has_value());
}

}  // namespace
}  // namespace retreat::modules_resolver
