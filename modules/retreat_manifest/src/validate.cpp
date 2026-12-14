#include "retreat_manifest/validate.hpp"

#include <algorithm>
#include <format>
#include <set>
#include <string>

#include "retreat_manifest/source_scan.hpp"

namespace retreat::modules_manifest {
namespace {

struct Kind {
    std::string_view singular;
    std::string_view key;
    std::string_view call;
};

void compare(const std::string& id, const Kind& kind, const std::vector<std::string>& declared,
             const Registrations& found, std::vector<Problem>& problems) {
    for (const std::string& name : declared) {
        if (std::ranges::find(found.ids, name) == found.ids.end()) {
            problems.push_back(Problem{
                .module = id,
                .message =
                    std::format("manifest lists {} `{}` but the source never calls {}(app, \"{}\"...); remove it "
                                "from `{}` or register it",
                                kind.singular, name, kind.call, name, kind.key)});
        }
    }
    for (const std::string& name : found.ids) {
        if (std::ranges::find(declared, name) == declared.end()) {
            problems.push_back(Problem{
                .module = id,
                .message = std::format("the source registers {} `{}` but the manifest `{}` does not list it; add it",
                                       kind.singular, name, kind.key)});
        }
    }
    if (found.unreadable > 0) {
        problems.push_back(Problem{
            .module = id,
            .message = std::format("{} {} call(s) do not name the {} with a string literal, so the manifest cannot be "
                                   "checked; write the id at the call",
                                   found.unreadable, kind.call, kind.singular)});
    }
}

}  // namespace

std::vector<Problem> check_against_source(const Manifest& manifest, std::string_view source) {
    std::vector<Problem> problems;
    compare(manifest.id, Kind{.singular = "command", .key = "commands", .call = "register_command"}, manifest.commands,
            registered_commands(source), problems);
    compare(manifest.id, Kind{.singular = "action", .key = "actions", .call = "register_action"}, manifest.actions,
            registered_actions(source), problems);
    const std::string install = std::format("install_{}", manifest.id);
    if (!defines_function(source, install)) {
        problems.push_back(Problem{
            .module = manifest.id,
            .message = std::format("entry point `{}` not found: the source needs `void {}(engine_api::App& app)` in "
                                   "namespace retreat::modules_{}",
                                   install, install, manifest.id)});
    }
    return problems;
}

std::vector<Problem> find_duplicates(std::span<const Manifest* const> manifests) {
    std::vector<Problem> problems;
    std::set<std::string_view> ids;
    std::set<std::string_view> commands;
    std::set<std::string_view> actions;
    for (const Manifest* const manifest : manifests) {
        if (!ids.insert(manifest->id).second) {
            problems.push_back(Problem{
                .module = manifest->id,
                .message =
                    std::format("module id `{}` is used by more than one module; ids must be unique", manifest->id)});
        }
        for (const std::string& command : manifest->commands) {
            if (!commands.insert(command).second) {
                problems.push_back(Problem{
                    .module = manifest->id,
                    .message = std::format(
                        "command `{}` is also registered by another module; command ids must be unique", command)});
            }
        }
        for (const std::string& action : manifest->actions) {
            if (!actions.insert(action).second) {
                problems.push_back(Problem{
                    .module = manifest->id,
                    .message = std::format(
                        "input action `{}` is also registered by another module; action ids must be unique", action)});
            }
        }
    }
    return problems;
}

}  // namespace retreat::modules_manifest
