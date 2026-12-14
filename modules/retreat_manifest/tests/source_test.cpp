// Replaces crates/retreat_manifest/tests/manifest/{scanner,validator,dependencies}.rs.
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "retreat_manifest/dependencies.hpp"
#include "retreat_manifest/source_scan.hpp"
#include "retreat_manifest/validate.hpp"

namespace retreat::modules_manifest {
namespace {

using Ids = std::vector<std::string>;

TEST(Scanner, FindsCommandsAcrossLinesAndIgnoresCommentsAndDeclarations) {
    const std::string source = R"cpp(
        // register_command(app, "commented.out", "x", f);
        /* register_command(app, "block.out", "x", f); */
        void register_command(App& app, std::string_view id);
        register_command(app, "a.one", "a.one", &f);
        api::register_command(app, "a.two", "a.two <x>", &g);
        const char quote = '"';
        const int big = 1'000'000;
        const auto raw = R"(register_command(app, "raw.out", "x", f))";
        register_command(app, "a.three", "a.three", &h);
    )cpp";
    const Registrations found = registered_commands(source);
    EXPECT_EQ(found.ids, (Ids{"a.one", "a.two", "a.three"}));
    EXPECT_EQ(found.unreadable, 0U);
}

TEST(Scanner, AUtf8CharacterLiteralDoesNotHideARegistration) {
    const Registrations found = registered_commands(R"cpp(auto q = u8'"';
                                                          register_command(app, "a.go", "a.go", &f);
                                                          auto r = "x";)cpp");
    EXPECT_EQ(found.ids, Ids{"a.go"});
}

TEST(Scanner, ACommandIdThatIsNotALiteralIsUnreadable) {
    const Registrations found = registered_commands(R"cpp(register_command(app, command_id, "a.go", &f);)cpp");
    EXPECT_TRUE(found.ids.empty());
    EXPECT_EQ(found.unreadable, 1U);
}

TEST(Scanner, FindsActionsFromDesignatedInitializersAndHelpers) {
    const std::string source = R"cpp(
        register_action(app, InputAction{.command_line = "a.go", .id = "jump", .default_keys = {}});
        register_action(app, held_action("left", InputKey::ArrowLeft));
        register_action(app, prebuilt);
    )cpp";
    const Registrations found = registered_actions(source);
    EXPECT_EQ(found.ids, (Ids{"jump", "left"}));
    EXPECT_EQ(found.unreadable, 1U);
}

TEST(Scanner, TheEntryPointMustBeDefinedNotOnlyNamed) {
    EXPECT_TRUE(defines_function("void install_d(engine_api::App& app) {\n}", "install_d"));
    EXPECT_TRUE(defines_function("void install_d(App&) noexcept {}", "install_d"));
    EXPECT_TRUE(defines_function("void retreat::modules_d::install_d(App& app) {}", "install_d"));
    EXPECT_FALSE(defines_function("void install_d(App& app);", "install_d"));
    EXPECT_FALSE(defines_function("install_d(app);", "install_d"));
    EXPECT_FALSE(defines_function("void install_dd(App& app) {}", "install_d"));
}

Manifest demo(const std::string& id, const Ids& commands, const Ids& actions) {
    Manifest manifest;
    manifest.package_name = "retreat_module_" + id;
    manifest.id = id;
    manifest.commands = commands;
    manifest.actions = actions;
    return manifest;
}

constexpr std::string_view source = R"cpp(
    void install_d(engine_api::App& app) {
        register_command(app, "d.go", "d.go", &go);
        register_action(app, InputAction{.id = "go", .command_line = "d.go"});
    }
)cpp";

TEST(Validator, MatchingSourceHasNoProblems) {
    EXPECT_TRUE(check_against_source(demo("d", {"d.go"}, {"go"}), source).empty());
}

TEST(Validator, ACommandListedButNeverRegistered) {
    const auto problems = check_against_source(demo("d", {"d.go", "d.ghost"}, {"go"}), source);
    ASSERT_EQ(problems.size(), 1U);
    EXPECT_NE(problems[0].message.find("d.ghost"), std::string::npos);
}

TEST(Validator, ACommandRegisteredButNotListed) {
    const auto problems = check_against_source(demo("d", {}, {"go"}), source);
    ASSERT_EQ(problems.size(), 1U);
    EXPECT_NE(problems[0].message.find("`d.go`"), std::string::npos);
    EXPECT_NE(problems[0].message.find("add it"), std::string::npos);
}

TEST(Validator, AnActionMismatchIsReportedBothWays) {
    EXPECT_EQ(check_against_source(demo("d", {"d.go"}, {"other"}), source).size(), 2U);
}

TEST(Validator, AMissingEntryPointIsReported) {
    const auto problems = check_against_source(demo("d", {}, {}), "");
    ASSERT_EQ(problems.size(), 1U);
    EXPECT_NE(problems[0].message.find("`install_d`"), std::string::npos);
}

TEST(Validator, DuplicatesAcrossModulesAreFound) {
    const Manifest a = demo("a", {"x.go"}, {"go"});
    const Manifest b = demo("b", {"x.go"}, {"go"});
    const std::vector<const Manifest*> pair{&a, &b};
    EXPECT_EQ(find_duplicates(pair).size(), 2U);
    const std::vector<const Manifest*> twice{&a, &a};
    EXPECT_NE(find_duplicates(twice).front().message.find("module id"), std::string::npos);
}

TEST(Dependencies, TheContractsAreAllowed) {
    const std::string cmake = R"(retreat_add_library(retreat_module_a src/a.cpp)
        # target_link_libraries(retreat_module_a PUBLIC retreat_module_health)
        target_link_libraries(retreat_module_a PUBLIC retreat_engine_api retreat_gameplay_api
                              PRIVATE nlohmann_json::nlohmann_json)
        target_link_libraries(retreat_module_a_test PRIVATE GTest::gtest_main))";
    EXPECT_TRUE(check_link_libraries("retreat_module_a", cmake, module_dependencies()).empty());
    const std::string includes = R"cpp(#include <vector>
#include <nlohmann/json.hpp>
#include "retreat_engine_api/app.hpp"
#include "retreat_module_a/module.hpp"
#include <gtest/gtest.h>
                                       // #include "retreat_module_health/module.hpp")cpp";
    EXPECT_TRUE(check_includes("retreat_module_a", includes, module_dependencies()).empty());
}

TEST(Dependencies, AnotherModuleTheEngineAndGlmAreRefused) {
    const auto linked = check_link_libraries(
        "retreat_module_a", "target_link_libraries(retreat_module_a PRIVATE retreat_module_health glm::glm)",
        module_dependencies());
    ASSERT_EQ(linked.size(), 2U);
    EXPECT_NE(linked[0].message.find("`retreat_module_health`"), std::string::npos);
    for (const std::string_view line : {"#include \"retreat_module_health/module.hpp\"", "#include <glm/glm.hpp>",
                                        "#include \"retreat_engine_core/app.hpp\""}) {
        EXPECT_EQ(check_includes("retreat_module_a", line, module_dependencies()).size(), 1U) << line;
    }
}

TEST(Dependencies, OtherSpellingsAndPathsAreRefusedToo) {
    for (const std::string_view cmake :
         {"target_link_libraries (a PRIVATE retreat_module_b)", "TARGET_LINK_LIBRARIES(a PRIVATE retreat_module_b)",
          "target_sources(a PRIVATE ../retreat_module_b/src/x.cpp)"}) {
        EXPECT_EQ(check_link_libraries("a", cmake, module_dependencies()).size(), 1U) << cmake;
    }
    EXPECT_TRUE(check_link_libraries("a", "#[[\ntarget_link_libraries(a glm::glm)\n]]", module_dependencies()).empty());
    for (const std::string_view line :
         {"#  include \"retreat_module_b/module.hpp\"", "#include \"../retreat_module_b/include/module.hpp\""}) {
        EXPECT_EQ(check_includes("a", line, module_dependencies()).size(), 1U) << line;
    }
}

TEST(Dependencies, AContractMayNotDependOnAModuleOrTheEngine) {
    const std::string cmake = "target_link_libraries(c PRIVATE retreat_module_health retreat_engine_core)";
    EXPECT_EQ(check_link_libraries("c", cmake, contract_dependencies()).size(), 2U);
}

}  // namespace
}  // namespace retreat::modules_manifest
