#include "retreat_manifest/workspace.hpp"

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <system_error>
#include <vector>

#include "retreat_manifest/dependencies.hpp"
#include "retreat_manifest/validate.hpp"

namespace retreat::modules_manifest {
namespace {

namespace fs = std::filesystem;

[[nodiscard]] std::optional<std::string> read_file(const fs::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return std::nullopt;
    }
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

// UTF-8, because `path::string()` throws on a name the Windows code page cannot hold.
[[nodiscard]] std::string utf8(const fs::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

// The `.cpp` and `.hpp` files under `directory`, sorted, so the result does not depend on the file system. Empty
// when the folder does not exist; a folder that cannot be walked completely is a problem.
[[nodiscard]] std::vector<fs::path> cpp_files(const fs::path& directory, const std::string& who,
                                              std::vector<Problem>& problems) {
    std::vector<fs::path> paths;
    std::error_code error;
    if (!fs::exists(directory, error)) {
        return paths;
    }
    for (fs::recursive_directory_iterator entry(directory, error), end; !error && entry != end;
         entry.increment(error)) {
        const fs::path extension = entry->path().extension();
        std::error_code unreadable;
        const bool is_folder = entry->is_directory(unreadable);
        if (!is_folder && (extension == ".cpp" || extension == ".hpp")) {
            paths.push_back(entry->path());
        }
    }
    if (error) {
        problems.push_back(
            Problem{.module = who,
                    .message = std::format("cannot read the source in {}: {}", utf8(directory), error.message())});
    }
    std::ranges::sort(paths);
    return paths;
}

// Every `#include` of the files under `directory` obeys the dependency rule. Returns their text.
[[nodiscard]] std::string check_folder_sources(const fs::path& directory, const std::string& who,
                                               std::span<const std::string_view> allowed,
                                               std::vector<Problem>& problems) {
    std::string text;
    for (const fs::path& path : cpp_files(directory, who, problems)) {
        const std::optional<std::string> file = read_file(path);
        if (!file) {
            problems.push_back(Problem{.module = who, .message = std::format("cannot read {}", utf8(path))});
            continue;
        }
        std::ranges::move(check_includes(who, *file, allowed), std::back_inserter(problems));
        text += *file;
        text += '\n';
    }
    return text;
}

// The CMake and include rules of one library folder. Returns the text of `include/` and `src/`.
[[nodiscard]] std::string check_library(const fs::path& directory, const std::string& who,
                                        std::span<const std::string_view> allowed, std::vector<Problem>& problems) {
    const std::optional<std::string> cmake = read_file(directory / "CMakeLists.txt");
    if (cmake) {
        std::ranges::move(check_link_libraries(who, *cmake, allowed), std::back_inserter(problems));
    }
    std::string source = check_folder_sources(directory / "include", who, allowed, problems);
    source += check_folder_sources(directory / "src", who, allowed, problems);
    std::vector<std::string_view> in_tests(allowed.begin(), allowed.end());
    std::ranges::copy(test_only_dependencies(), std::back_inserter(in_tests));
    static_cast<void>(check_folder_sources(directory / "tests", who, in_tests, problems));
    return source;
}

// A shared library may be absent (a test checkout, or not ported yet), but when present it stays below modules.
void check_shared_library(const fs::path& directory, const std::string& who, std::span<const std::string_view> allowed,
                          std::vector<Problem>& problems) {
    std::error_code error;
    if (!fs::is_directory(directory, error)) {
        return;
    }
    if (!fs::exists(directory / "CMakeLists.txt", error)) {
        problems.push_back(Problem{.module = who, .message = "the folder has no CMakeLists.txt; add it"});
    }
    static_cast<void>(check_library(directory, who, allowed, problems));
}

void load_module(const fs::path& directory, WorkspaceReport& report, bool check_source) {
    const std::string name = utf8(directory.filename());
    const std::optional<std::string> text = read_file(directory / "module.json");
    if (!text) {
        report.problems.push_back(Problem{
            .module = name,
            .message =
                std::format("cannot read {}; every module folder has a module.json", utf8(directory / "module.json"))});
        return;
    }
    const std::expected<Manifest, std::vector<Problem>> manifest = parse_manifest(name, *text);
    if (!manifest) {
        std::ranges::copy(manifest.error(), std::back_inserter(report.problems));
        return;
    }
    std::error_code error;
    const bool has_library = fs::exists(directory / "CMakeLists.txt", error);
    if (!check_source) {
        // Only the manifest was asked for.
    } else if (has_library) {
        const std::string source = check_library(directory, name, module_dependencies(), report.problems);
        std::ranges::move(check_against_source(*manifest, source), std::back_inserter(report.problems));
    } else if (fs::exists(directory / "src", error) || fs::exists(directory / "include", error)) {
        report.problems.push_back(Problem{
            .module = manifest->id,
            .message = "the folder has C++ sources but no CMakeLists.txt, so nothing builds or checks them; add it"});
    }
    report.modules.push_back(LoadedModule{.directory = directory, .manifest = *manifest, .has_library = has_library});
}

}  // namespace

std::vector<fs::path> module_folders(const fs::path& root, std::vector<Problem>& problems) {
    const fs::path modules = root / "modules";
    std::vector<fs::path> directories;
    std::error_code error;
    for (fs::directory_iterator entry(modules, error), end; !error && entry != end; entry.increment(error)) {
        if (entry->is_directory(error) && utf8(entry->path().filename()).starts_with("retreat_module_")) {
            directories.push_back(entry->path());
        }
    }
    if (error) {
        problems.push_back(Problem{.module = "<workspace>",
                                   .message = std::format("cannot read {}: {}; pass the Retreat-Modules checkout root",
                                                          utf8(modules), error.message())});
        return {};
    }
    std::ranges::sort(directories);
    return directories;
}

void validate_module_folder(const fs::path& directory, WorkspaceReport& report) {
    load_module(directory, report, true);
}

void validate_shared_library(const fs::path& root, std::string_view name, std::vector<Problem>& problems) {
    const bool is_contract = std::ranges::find(contract_crates(), name) != contract_crates().end();
    check_shared_library(root / "modules" / name, std::string(name),
                         is_contract ? contract_dependencies() : library_dependencies(), problems);
}

void validate_shared_libraries(const fs::path& root, std::vector<Problem>& problems) {
    // A shared library may be absent (a test checkout, or not ported yet), but when present it stays below modules.
    for (const std::string_view name : contract_crates()) {
        validate_shared_library(root, name, problems);
    }
    for (const std::string_view name : library_crates()) {
        validate_shared_library(root, name, problems);
    }
}

void check_uniqueness(WorkspaceReport& report) {
    std::vector<const Manifest*> manifests;
    manifests.reserve(report.modules.size());
    for (const LoadedModule& module : report.modules) {
        manifests.push_back(&module.manifest);
    }
    std::ranges::move(find_duplicates(manifests), std::back_inserter(report.problems));
}

WorkspaceReport load_manifests(const fs::path& root) {
    WorkspaceReport report;
    for (const fs::path& directory : module_folders(root, report.problems)) {
        load_module(directory, report, false);
    }
    check_uniqueness(report);
    return report;
}

WorkspaceReport validate_workspace(const fs::path& root) {
    WorkspaceReport report;
    const std::vector<fs::path> directories = module_folders(root, report.problems);
    if (!report.problems.empty()) {
        return report;
    }
    for (const fs::path& directory : directories) {
        validate_module_folder(directory, report);
    }
    validate_shared_libraries(root, report.problems);
    check_uniqueness(report);
    return report;
}

}  // namespace retreat::modules_manifest
