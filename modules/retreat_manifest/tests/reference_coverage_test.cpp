// Every value the Rust build recorded in `migration/reference/` is replayed by a C++ test, or listed with the reason it
// is not: `migration/coverage.json` is that list (CLAUDE.md "Rust golden coverage"). This test fails when a reference
// entry is missing from it, when it lists an entry that no longer exists, and when a test it names does not read the
// entry or is not compiled, so coverage cannot silently shrink. Native only.
#include <gtest/gtest.h>

#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <nlohmann/json.hpp>
#include <set>
#include <string>
#include <vector>

namespace retreat::modules_manifest {
namespace {

using Json = nlohmann::ordered_json;

constexpr const char* modules_root = RETREAT_MODULES_ROOT;

std::string text_of(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

// What the coverage check needs of a reference file: its top-level keys and which of them hold a string (the
// generator's prose notes). Read with a SAX handler that builds nothing: building the whole document takes a
// quarter of a second for the biggest file in a debug build, and every value below the top level is the golden
// tests' business, not this one's.
struct TopLevelKeys : Json::json_sax_t {
    std::set<std::string> keys;
    std::set<std::string> prose;
    bool is_object = false;
    int depth = 0;
    std::string current;

    void value_at_top(bool is_string) {
        if (depth == 1 && !current.empty()) {
            keys.insert(current);
            if (is_string) {
                prose.insert(current);
            }
            current.clear();
        }
    }
    bool null() override {
        value_at_top(false);
        return true;
    }
    bool boolean(bool) override {
        value_at_top(false);
        return true;
    }
    bool number_integer(number_integer_t) override {
        value_at_top(false);
        return true;
    }
    bool number_unsigned(number_unsigned_t) override {
        value_at_top(false);
        return true;
    }
    bool number_float(number_float_t, const string_t&) override {
        value_at_top(false);
        return true;
    }
    bool string(string_t&) override {
        value_at_top(true);
        return true;
    }
    bool binary(binary_t&) override {
        return true;
    }
    bool start_object(std::size_t) override {
        if (depth == 0) {
            is_object = true;
        } else if (depth == 1 && !current.empty()) {
            keys.insert(current);
        }
        ++depth;
        return true;
    }
    bool end_object() override {
        --depth;
        if (depth == 1) {
            current.clear();
        }
        return true;
    }
    bool start_array(std::size_t) override {
        if (depth == 1 && !current.empty()) {
            keys.insert(current);
        }
        ++depth;
        return true;
    }
    bool end_array() override {
        --depth;
        if (depth == 1) {
            current.clear();
        }
        return true;
    }
    bool key(string_t& name) override {
        if (depth == 1) {
            current = name;
        }
        return true;
    }
    bool parse_error(std::size_t, const std::string&, const nlohmann::detail::exception&) override {
        return false;
    }
};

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
    static std::map<std::string, std::string> sources;  // a test file is named by many entries: read it once
    const std::string& source = sources.try_emplace(test, text_of(path)).first->second;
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

Json read_coverage() {
    return Json::parse(text_of(std::filesystem::path{modules_root} / "migration" / "coverage.json"), nullptr, false);
}

TEST(ReferenceCoverage, EveryReferenceFileHasItsOwnBlockInTheList) {
    const Json coverage = read_coverage();
    ASSERT_FALSE(coverage.is_discarded()) << "migration/coverage.json is missing or not JSON";
    std::set<std::string> listed;
    for (const auto& [file, entries] : coverage.items()) {
        listed.insert(file);
    }
    EXPECT_EQ(listed, reference_files()) << "every reference file has its own block in migration/coverage.json";
}

// One reference file per case (the files together are 3 MB of JSON: read in one test they take seconds in debug).
class ReferenceFile : public testing::TestWithParam<std::string> {};

TEST_P(ReferenceFile, EveryRecordedEntryIsReplayedOrListedWithAReason) {
    const std::string& file = GetParam();
    const Json coverage = read_coverage();
    ASSERT_FALSE(coverage.is_discarded()) << "migration/coverage.json is missing or not JSON";
    ASSERT_TRUE(coverage.contains(file)) << file << ": no block in migration/coverage.json";
    const Json& entries = coverage.at(file);
    // A record file is one value; every other file is checked entry by entry.
    std::set<std::string> recorded{"*"};
    std::set<std::string> prose;
    if (!file.starts_with("records_account/")) {
        TopLevelKeys top;
        const std::string reference_text =
            text_of(std::filesystem::path{modules_root} / "migration" / "reference" / file);
        ASSERT_TRUE(Json::sax_parse(reference_text, &top)) << file << " is not JSON";
        ASSERT_TRUE(top.is_object) << file;
        recorded = top.keys;
        prose = top.prose;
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

std::string case_name(const testing::TestParamInfo<std::string>& info) {
    std::string name;
    for (const char letter : info.param) {
        name += std::isalnum(static_cast<unsigned char>(letter)) != 0 ? letter : '_';
    }
    return name;
}

std::vector<std::string> reference_file_list() {
    const std::set<std::string> files = reference_files();
    return {files.begin(), files.end()};
}

INSTANTIATE_TEST_SUITE_P(Files, ReferenceFile, testing::ValuesIn(reference_file_list()), case_name);

}  // namespace
}  // namespace retreat::modules_manifest
