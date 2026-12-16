// Every value the Rust build recorded in `migration/reference/` is replayed by a C++ test, or listed with the reason it
// is not: `migration/coverage.json` is that list (CLAUDE.md "Rust golden coverage"). This test fails when a reference
// entry is missing from it, when it lists an entry that no longer exists, and when a test it names does not read the
// entry or is not compiled, so coverage cannot silently shrink. Native only.
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <nlohmann/json.hpp>
#include <set>
#include <string>

namespace retreat::modules_manifest {
namespace {

using Json = nlohmann::ordered_json;

constexpr const char* modules_root = RETREAT_MODULES_ROOT;

std::string text_of(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

// Every reference file, as the name the coverage list uses ("combat.json", "records_account/world_dev.json").
std::set<std::string> reference_files() {
    const std::filesystem::path folder = std::filesystem::path{modules_root} / "migration" / "reference";
    std::set<std::string> files;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(folder)) {
        if (entry.path().extension() == ".json") {
            files.insert(entry.path().lexically_relative(folder).generic_string());
        }
    }
    return files;
}

// The test file exists, reads `file` and `entry`, and its library's CMakeLists compiles it.
void expect_replays(const std::string& test, const std::string& file, const std::string& entry) {
    const std::filesystem::path path = std::filesystem::path{modules_root} / test;
    const std::string source = text_of(path);
    const std::string what = file + " " + entry + " -> " + test;
    ASSERT_FALSE(source.empty()) << what << ": no such test file";
    const std::string name = std::filesystem::path(file).filename().string();
    EXPECT_NE(source.find(name), std::string::npos) << what << ": the test never names " << name;
    if (entry != "*") {
        EXPECT_NE(source.find('"' + entry + '"'), std::string::npos)
            << what << ": the test never reads \"" << entry << '"';
    }
    const std::string library = path.parent_path().parent_path().filename().string();
    EXPECT_NE(
        text_of(std::filesystem::path{modules_root} / "modules" / "always_tests.json").find('"' + library + "_test\""),
        std::string::npos)
        << what << ": " << library << "_test is not in modules/always_tests.json, so --fast would skip it";
    const std::string cmake = text_of(path.parent_path().parent_path() / "CMakeLists.txt");
    EXPECT_NE(cmake.find("tests/" + path.filename().string()), std::string::npos) << what << ": not compiled";
}

TEST(ReferenceCoverage, EveryRecordedEntryIsReplayedOrListedWithAReason) {
    const Json coverage =
        Json::parse(text_of(std::filesystem::path{modules_root} / "migration" / "coverage.json"), nullptr, false);
    ASSERT_FALSE(coverage.is_discarded()) << "migration/coverage.json is missing or not JSON";

    std::set<std::string> listed;
    for (const auto& [file, entries] : coverage.items()) {
        listed.insert(file);
    }
    EXPECT_EQ(listed, reference_files()) << "every reference file has its own block in migration/coverage.json";

    for (const std::string& file : reference_files()) {
        if (!coverage.contains(file)) {
            continue;
        }
        const Json& entries = coverage.at(file);
        // A record file is one value; every other file is checked entry by entry.
        std::set<std::string> recorded{"*"};
        std::set<std::string> prose;
        if (!file.starts_with("records_account/")) {
            const Json reference = Json::parse(
                text_of(std::filesystem::path{modules_root} / "migration" / "reference" / file), nullptr, false);
            ASSERT_TRUE(reference.is_object()) << file;
            recorded.clear();
            for (const auto& [key, value] : reference.items()) {
                recorded.insert(key);
                if (value.is_string()) {
                    prose.insert(key);
                }
            }
        }
        std::set<std::string> covered;
        for (const auto& [entry, by] : entries.items()) {
            covered.insert(entry);
            if (by.is_array()) {
                EXPECT_FALSE(by.empty()) << file << " " << entry << ": no test and no reason";
                for (const Json& test : by) {
                    expect_replays(test.get<std::string>(), file, entry);
                }
            } else {
                ASSERT_TRUE(by.is_object() && !by.value("not_replayed", std::string()).empty())
                    << file << " " << entry << R"(: a test list, or {"not_replayed": "<reason>"})";
                // Only the generator's prose notes may be waived: recorded data is always replayed.
                EXPECT_TRUE(prose.contains(entry)) << file << " " << entry << " holds data, so a test replays it";
            }
        }
        EXPECT_EQ(covered, recorded) << file << ": migration/coverage.json lists exactly its entries";
    }
}

}  // namespace
}  // namespace retreat::modules_manifest
