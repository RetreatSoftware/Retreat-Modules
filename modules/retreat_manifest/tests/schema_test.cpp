// Replaces crates/retreat_manifest/tests/manifest/schema.rs and the version rules of the semver crate.
#include <gtest/gtest.h>

#include <string>
#include <string_view>

#include "retreat_manifest/manifest.hpp"

namespace retreat::modules_manifest {
namespace {

constexpr std::string_view valid = R"({
  "manifest_version": 1,
  "id": "demo",
  "display_name": "Demo",
  "summary": "A demo.",
  "plugin": "retreat::modules_demo::install_demo",
  "commands": ["demo.go"],
  "actions": ["go"],
  "requires": ["input", "networking"],
  "engine_api": "0.1",
  "targets": ["native", "wasm"],
  "network_role": "both"
})";

std::string with(std::string_view from, std::string_view to) {
    std::string text(valid);
    const std::size_t at = text.find(from);
    EXPECT_NE(at, std::string::npos) << "test bug: " << from << " is not in the manifest";
    return at == std::string::npos ? text : text.replace(at, from.size(), to);
}

std::string errors(std::string_view text) {
    const auto manifest = parse_manifest("retreat_module_demo", text);
    EXPECT_FALSE(manifest.has_value()) << "manifest should be invalid";
    std::string all;
    if (!manifest) {
        for (const Problem& problem : manifest.error()) {
            all += to_text(problem) + "\n";
        }
    }
    return all;
}

bool has(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

TEST(Schema, AValidManifestParses) {
    const auto manifest = parse_manifest("retreat_module_demo", valid);
    ASSERT_TRUE(manifest.has_value());
    EXPECT_EQ(manifest->id, "demo");
    EXPECT_EQ(manifest->targets, (std::vector{Target::Native, Target::Wasm}));
    EXPECT_EQ(manifest->network_role, NetworkRole::Both);
    EXPECT_EQ(manifest->engine_api.to_text(), "^0.1");
}

TEST(Schema, TextThatIsNotAJsonObjectSaysSo) {
    EXPECT_TRUE(has(errors("{ nope"), "module.json is not a JSON object"));
    EXPECT_TRUE(has(errors("[1]"), "module.json is not a JSON object"));
}

TEST(Schema, UnknownMissingAndRepeatedKeysAreRejected) {
    EXPECT_TRUE(has(errors(with(R"("id": "demo",)", R"("id": "demo", "surprise": 1,)")), "`surprise`"));
    EXPECT_TRUE(has(errors(with(R"("summary": "A demo.",)", "")), "has no `summary`"));
    EXPECT_TRUE(has(errors(with(R"("id": "demo",)", R"("id": "demo", "id": "demo",)")), "`id` twice"));
}

TEST(Schema, ValuesOfTheWrongTypeAreRejected) {
    for (const std::string_view version : {"1.0", "-1", R"("1")", "99999999999"}) {
        const std::string text =
            with(R"("manifest_version": 1)", std::string(R"("manifest_version": )") + std::string(version));
        EXPECT_TRUE(has(errors(text), "`manifest_version` must be a whole number")) << version;
    }
    EXPECT_TRUE(has(errors(with(R"(["demo.go"])", "[1]")), "`commands` must be a list of strings"));
    EXPECT_TRUE(has(errors(with(R"("network_role": "both")", R"("network_role": "peer")")), "`network_role` must be"));
    EXPECT_TRUE(has(errors(with(R"("native", "wasm")", R"("native", "xbox")")), "`xbox`"));
}

TEST(Schema, AWrongManifestVersionIsRejected) {
    EXPECT_TRUE(has(errors(with(R"("manifest_version": 1)", R"("manifest_version": 3)")), "manifest_version is 3"));
}

TEST(Schema, AnUnknownCapabilityListsTheKnownOnes) {
    const std::string text = errors(with(R"("networking"])", R"("networking", "teleport"])"));
    EXPECT_TRUE(has(text, "`teleport`") && has(text, "physics")) << text;
}

TEST(Schema, TheIdMustMatchTheFolderName) {
    EXPECT_TRUE(has(errors(with(R"("id": "demo")", R"("id": "other")")), "retreat_module_other"));
    EXPECT_TRUE(has(errors(with(R"("id": "demo")", R"("id": "Demo")")), "starting with a letter"));
}

TEST(Schema, ThePluginIsTheInstallFunctionOfThisModule) {
    EXPECT_TRUE(has(errors(with("retreat::modules_demo::install_demo", "elsewhere::install_demo")),
                    "must be `retreat::modules_demo::install_demo`"));
}

TEST(Schema, ACommandMustBeAreaDotVerb) {
    EXPECT_TRUE(has(errors(with(R"("demo.go")", R"("demogo")")), "area.verb"));
}

TEST(Schema, DuplicatesInsideAListAreRejected) {
    EXPECT_TRUE(has(errors(with(R"(["go"])", R"(["go", "go"])")), "actions lists `go` twice"));
    EXPECT_TRUE(has(errors(with(R"("native", "wasm")", R"("native", "native")")), "targets lists Native twice"));
}

TEST(Schema, EngineApiMustBeSemver) {
    EXPECT_TRUE(has(errors(with(R"("0.1")", R"("banana")")), "semver"));
}

TEST(Schema, NetworkingAndTheNetworkRoleGoTogether) {
    EXPECT_TRUE(has(errors(with(",\n  \"network_role\": \"both\"", "")), "network_role"));
    EXPECT_TRUE(has(errors(with(R"("input", "networking")", R"("input")")), "network_role is set"));
}

TEST(Schema, TargetsMustNotBeEmpty) {
    EXPECT_TRUE(has(errors(with(R"(["native", "wasm"])", "[]")), "targets must list"));
}

TEST(Schema, TheConfigPlaceholderMustBeEmpty) {
    EXPECT_TRUE(has(errors(with(R"("id": "demo",)", R"("id": "demo", "config": {"x": 1},)")), "config is a reserved"));
    EXPECT_TRUE(
        parse_manifest("retreat_module_demo", with(R"("id": "demo",)", R"("id": "demo", "config": {},)")).has_value());
}

TEST(Schema, ConflictsNeedManifestVersionTwoAndNameOtherModules) {
    const std::string conflicts = R"("id": "demo", "conflicts": ["inventory"],)";
    EXPECT_TRUE(has(errors(with(R"("id": "demo",)", conflicts)), "conflicts needs manifest_version = 2"));
    std::string two = with(R"("manifest_version": 1)", R"("manifest_version": 2)");
    two.replace(two.find(R"("id": "demo",)"), std::string_view(R"("id": "demo",)").size(), conflicts);
    const auto manifest = parse_manifest("retreat_module_demo", two);
    ASSERT_TRUE(manifest.has_value());
    EXPECT_EQ(manifest->conflicts, std::vector<std::string>{"inventory"});
    two.replace(two.find(R"("inventory")"), std::string_view(R"("inventory")").size(), R"("demo")");
    EXPECT_TRUE(has(errors(two), "lists the module itself"));
}

bool matches(std::string_view requirement, std::string_view version) {
    const auto parsed = VersionReq::parse(requirement);
    const auto found = Version::parse(version);
    EXPECT_TRUE(parsed.has_value() && found.has_value()) << requirement << " " << version;
    return parsed && found && parsed->matches(*found);
}

TEST(Semver, CaretKeepsTheLeftmostNonZeroNumber) {
    EXPECT_TRUE(matches("0.1", "0.1.7"));
    EXPECT_FALSE(matches("0.1", "0.2.0"));
    EXPECT_FALSE(matches("0.1", "1.0.0"));
    EXPECT_TRUE(matches("^1.2.3", "1.9.0"));
    EXPECT_FALSE(matches("^1.2.3", "1.2.2"));
    EXPECT_TRUE(matches("0.0.3", "0.0.3"));
    EXPECT_FALSE(matches("0.0.3", "0.0.4"));
    EXPECT_TRUE(matches("^0", "0.9.0"));
    EXPECT_FALSE(matches("^0.0", "0.1.0"));
}

TEST(Semver, TheOtherOperatorsAndLists) {
    EXPECT_TRUE(matches("~1.2.3", "1.2.9"));
    EXPECT_FALSE(matches("~1.2.3", "1.3.0"));
    EXPECT_TRUE(matches("=1.2", "1.2.5"));
    EXPECT_FALSE(matches(">1.2", "1.2.9"));
    EXPECT_TRUE(matches("<=1.2", "1.2.9"));
    EXPECT_TRUE(matches(">=0.1.0, <0.3", "0.2.4"));
    EXPECT_FALSE(matches(">=0.1.0, <0.3", "0.3.0"));
}

TEST(Semver, PartialVersionsMatchAsCargoMatchesThem) {
    EXPECT_TRUE(matches("~1", "1.9.0"));
    EXPECT_FALSE(matches("~1.2", "1.3.0"));
    EXPECT_FALSE(matches(">1", "1.9.9"));
    EXPECT_TRUE(matches(">1", "2.0.0"));
    EXPECT_FALSE(matches("<1.2.3", "1.2.3"));
    EXPECT_TRUE(matches(">=1", "1.0.0"));
    EXPECT_TRUE(matches("^0.0", "0.0.5"));
    EXPECT_FALSE(matches("^0.0.3", "0.1.3"));
}

TEST(Semver, WildcardsPrereleasesAndBadNumbersAreRefused) {
    for (const std::string_view text : {"*", "1.*", "1.0.0-rc.1", "01.0", "1.2.3.4", "", "^"}) {
        EXPECT_FALSE(VersionReq::parse(text).has_value()) << text;
    }
    EXPECT_FALSE(Version::parse("1.0").has_value());
}

}  // namespace
}  // namespace retreat::modules_manifest
