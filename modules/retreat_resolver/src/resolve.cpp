#include "retreat_resolver/resolve.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <set>

#include "retreat_manifest/capabilities.hpp"
#include "retreat_manifest/validate.hpp"

namespace retreat::modules_resolver {
namespace {

using modules_manifest::Manifest;
using modules_manifest::Problem;
using modules_manifest::Target;

[[nodiscard]] std::string available_ids(std::span<const Manifest> manifests) {
    std::set<std::string_view> ids;
    for (const Manifest& manifest : manifests) {
        ids.insert(manifest.id);
    }
    std::string text;
    for (const std::string_view id : ids) {
        text += text.empty() ? "" : ", ";
        text += id;
    }
    return text.empty() ? "none" : text;
}

[[nodiscard]] bool lists(const std::vector<std::string>& values, const std::string& value) {
    return std::ranges::find(values, value) != values.end();
}

// Every pair of selected modules where one lists the other in `conflicts` (once per pair).
void find_conflicts(const std::vector<const Manifest*>& selected, std::vector<Problem>& problems) {
    for (auto first = selected.begin(); first != selected.end(); ++first) {
        for (auto second = first + 1; second != selected.end(); ++second) {
            if (lists((*first)->conflicts, (*second)->id) || lists((*second)->conflicts, (*first)->id)) {
                problems.push_back(Problem{
                    .module = (*first)->id,
                    .message =
                        std::format("cannot be selected together with `{}`: they are alternatives; keep one of them",
                                    (*second)->id)});
            }
        }
    }
}

// The manifests of the selection. Two available manifests with one id are both taken, so the duplicate check
// reports the ambiguity.
[[nodiscard]] std::vector<const Manifest*> select(std::span<const std::string> selection,
                                                  std::span<const Manifest> manifests, std::vector<Problem>& problems) {
    std::vector<const Manifest*> selected;
    for (auto id = selection.begin(); id != selection.end(); ++id) {
        if (std::find(selection.begin(), id, *id) != id) {
            problems.push_back(Problem{.module = *id, .message = "selected twice; list each module once"});
            continue;
        }
        const std::size_t before = selected.size();
        for (const Manifest& manifest : manifests) {
            if (manifest.id == *id) {
                selected.push_back(&manifest);
            }
        }
        if (selected.size() == before) {
            problems.push_back(Problem{.module = *id,
                                       .message = std::format("no module with this id is available; available: {}",
                                                              available_ids(manifests))});
        }
    }
    return selected;
}

}  // namespace

std::string to_text(const ResolveError& error) {
    std::string text;
    for (const Problem& problem : error.problems) {
        text += text.empty() ? "" : "\n";
        text += modules_manifest::to_text(problem);
    }
    return text;
}

std::expected<Plan, ResolveError> resolve(std::span<const std::string> selection, std::span<const Manifest> manifests,
                                          const modules_manifest::Version& engine_version) {
    std::vector<Problem> problems;
    const std::vector<const Manifest*> selected = select(selection, manifests, problems);

    std::ranges::move(modules_manifest::find_duplicates(selected), std::back_inserter(problems));
    find_conflicts(selected, problems);

    for (const Manifest* const module : selected) {
        for (const std::string& name : module->requires_capabilities) {
            if (!modules_manifest::is_capability(name)) {
                problems.push_back(
                    Problem{.module = module->id,
                            .message = std::format("requires `{}`, which is not an engine capability", name)});
            }
        }
        if (!module->engine_api.matches(engine_version)) {
            problems.push_back(
                Problem{.module = module->id,
                        .message = std::format("needs engine_api `{}` but the engine is {}; pick a module release that "
                                               "supports this engine, or another engine version",
                                               module->engine_api.to_text(), engine_version.to_text())});
        }
    }

    Plan plan;
    for (const Target target : std::array{Target::Native, Target::Wasm}) {
        if (std::ranges::all_of(selected, [target](const Manifest* module) {
                return std::ranges::find(module->targets, target) != module->targets.end();
            })) {
            plan.targets.push_back(target);
        }
    }
    if (plan.targets.empty() && !selected.empty()) {
        problems.push_back(Problem{
            .module = "<selection>",
            .message = "the selected modules have no build target in common (one is native-only, another wasm-only); "
                       "remove one of them"});
    }

    if (!problems.empty()) {
        return std::unexpected(ResolveError{.problems = problems});
    }

    std::set<std::string> capabilities;
    for (const Manifest* const module : selected) {
        plan.modules.push_back(module->id);
        plan.plugins.push_back(module->plugin);
        capabilities.insert(module->requires_capabilities.begin(), module->requires_capabilities.end());
    }
    plan.networked = capabilities.contains("networking");
    plan.capabilities.assign(capabilities.begin(), capabilities.end());
    return plan;
}

}  // namespace retreat::modules_resolver
