#include "retreat_manifest/manifest.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <limits>
#include <nlohmann/json.hpp>
#include <set>

#include "retreat_manifest/capabilities.hpp"

namespace retreat::modules_manifest {
namespace {

using Json = nlohmann::ordered_json;

constexpr std::array<std::string_view, 13> known_keys{
    "manifest_version", "id",         "display_name", "summary",      "plugin", "commands", "actions",
    "requires",         "engine_api", "targets",      "network_role", "config", "conflicts"};

// The values of module.json with the right JSON types, before the meaning checks.
struct RawManifest {
    std::uint32_t version = 0;
    std::string id{};
    std::string display_name{};
    std::string summary{};
    std::string plugin{};
    std::vector<std::string> commands{};
    std::vector<std::string> actions{};
    std::vector<std::string> requires_capabilities{};
    std::string engine_api{};
    std::vector<Target> targets{};
    std::optional<NetworkRole> network_role{};
    bool config_is_empty = true;
    std::vector<std::string> conflicts{};
};

[[nodiscard]] bool is_lower(char c) {
    return c >= 'a' && c <= 'z';
}

// The keys an object of `text` repeats: nlohmann keeps the last one silently, a manifest must not.
[[nodiscard]] std::vector<std::string> repeated_keys(std::string_view text) {
    std::vector<std::set<std::string>> open_objects;
    std::vector<std::string> repeated;
    const Json::parser_callback_t callback = [&](int /*depth*/, Json::parse_event_t event, Json& parsed) {
        if (event == Json::parse_event_t::object_start) {
            open_objects.emplace_back();
        } else if (event == Json::parse_event_t::object_end) {
            open_objects.pop_back();
        } else if (event == Json::parse_event_t::key) {
            const std::string key = parsed.get<std::string>();
            if (!open_objects.back().insert(key).second) {
                repeated.push_back(key);
            }
        }
        return true;
    };
    const Json ignored = Json::parse(text, callback, false);
    static_cast<void>(ignored);
    return repeated;
}

// Reads typed values out of the document and collects what is missing or has the wrong type.
class Reader {
public:
    Reader(const Json& document, std::vector<std::string>& problems) : document_(document), problems_(problems) {}

    void text(const char* key, std::string& out) {
        const Json* const value = required(key);
        if (value == nullptr) {
            return;
        }
        if (!value->is_string()) {
            wrong_type(key, "a string");
            return;
        }
        out = value->get<std::string>();
    }

    void list(const char* key, std::vector<std::string>& out, bool is_required) {
        const Json* const value = is_required ? required(key) : optional(key);
        if (value == nullptr) {
            return;
        }
        if (!value->is_array() || !std::ranges::all_of(*value, [](const Json& item) { return item.is_string(); })) {
            wrong_type(key, "a list of strings");
            return;
        }
        out = value->get<std::vector<std::string>>();
    }

    void version(std::uint32_t& out) {
        const Json* const value = required("manifest_version");
        if (value == nullptr) {
            return;
        }
        if (!value->is_number_unsigned() || value->get<std::uint64_t>() > std::numeric_limits<std::uint32_t>::max()) {
            wrong_type("manifest_version", "a whole number");
            return;
        }
        out = static_cast<std::uint32_t>(value->get<std::uint64_t>());
    }

    void targets(std::vector<Target>& out) {
        std::vector<std::string> names;
        list("targets", names, true);
        for (const std::string& name : names) {
            if (name == "native") {
                out.push_back(Target::Native);
            } else if (name == "wasm") {
                out.push_back(Target::Wasm);
            } else {
                problems_.push_back(std::format(R"(targets entry `{}` must be "native" or "wasm")", name));
            }
        }
    }

    void network_role(std::optional<NetworkRole>& out) {
        const Json* const value = optional("network_role");
        if (value == nullptr) {
            return;
        }
        const std::string name = value->is_string() ? value->get<std::string>() : std::string{};
        if (name == "server") {
            out = NetworkRole::Server;
        } else if (name == "client") {
            out = NetworkRole::Client;
        } else if (name == "both") {
            out = NetworkRole::Both;
        } else {
            wrong_type("network_role", R"("server", "client" or "both")");
        }
    }

    void config(bool& is_empty) {
        const Json* const value = optional("config");
        if (value == nullptr) {
            return;
        }
        if (!value->is_object()) {
            wrong_type("config", "an object");
            return;
        }
        is_empty = value->empty();
    }

private:
    [[nodiscard]] const Json* optional(const char* key) const {
        const auto found = document_.find(key);
        return found == document_.end() ? nullptr : &*found;
    }

    [[nodiscard]] const Json* required(const char* key) {
        const Json* const value = optional(key);
        if (value == nullptr) {
            problems_.push_back(std::format("module.json has no `{}`; add it", key));
        }
        return value;
    }

    void wrong_type(std::string_view key, std::string_view expected) {
        problems_.push_back(std::format("`{}` must be {}", key, expected));
    }

    const Json& document_;
    std::vector<std::string>& problems_;
};

// Each entry has the right format and there are no duplicates.
template <typename Predicate>
void check_list(std::string_view key, const std::vector<std::string>& values, Predicate is_valid,
                std::string_view expected, std::vector<std::string>& problems) {
    for (auto value = values.begin(); value != values.end(); ++value) {
        if (!is_valid(*value)) {
            problems.push_back(std::format("{} entry `{}` must be {}", key, *value, expected));
        }
        if (std::find(values.begin(), value, *value) != value) {
            problems.push_back(std::format("{} lists `{}` twice", key, *value));
        }
    }
}

[[nodiscard]] std::string known_capability_names() {
    std::string names;
    for (const std::string_view name : capabilities) {
        names += names.empty() ? "" : ", ";
        names += name;
    }
    return names;
}

// The checks of what the values mean, in the order of the Rust validator.
void check_meaning(std::string_view folder_name, const RawManifest& raw, VersionReq& engine_api,
                   std::vector<std::string>& problems) {
    if (raw.version < 1 || raw.version > manifest_version) {
        problems.push_back(std::format(
            "manifest_version is {}, this validator reads 1 to {}; set manifest_version = 1 (or 2 to use `conflicts`)",
            raw.version, manifest_version));
    }
    if (raw.version < 2 && !raw.conflicts.empty()) {
        problems.emplace_back("conflicts needs manifest_version = 2; set manifest_version = 2");
    }
    check_list("conflicts", raw.conflicts, is_snake_id, "a module id in lowercase snake_case", problems);
    if (std::ranges::find(raw.conflicts, raw.id) != raw.conflicts.end()) {
        problems.emplace_back("conflicts lists the module itself");
    }
    if (!is_snake_id(raw.id)) {
        problems.push_back(
            std::format("id `{}` must be lowercase letters, digits and `_`, starting with a letter", raw.id));
    } else if (folder_name != std::format("retreat_module_{}", raw.id)) {
        problems.push_back(
            std::format("id `{}` does not match the folder name `{}`; the folder must be named `retreat_module_{}`",
                        raw.id, folder_name, raw.id));
    }
    for (const auto& [key, value] : {std::pair<std::string_view, const std::string&>{"display_name", raw.display_name},
                                     std::pair<std::string_view, const std::string&>{"summary", raw.summary}}) {
        if (value.find_first_not_of(" \t\r\n\f\v") == std::string::npos) {
            problems.push_back(std::format("{} must not be empty", key));
        }
    }
    const std::string entry_point = std::format("retreat::modules_{}::install_{}", raw.id, raw.id);
    if (raw.plugin != entry_point) {
        problems.push_back(std::format("plugin `{}` must be `{}`", raw.plugin, entry_point));
    }
    check_list("commands", raw.commands, is_command_id, "`area.verb` in lowercase snake_case", problems);
    check_list("actions", raw.actions, is_snake_id, "lowercase snake_case", problems);
    check_list("requires", raw.requires_capabilities, [](std::string_view) { return true; }, "a name", problems);
    for (const std::string& name : raw.requires_capabilities) {
        if (!is_capability(name)) {
            problems.push_back(
                std::format("requires `{}` is not an engine capability; known: {}", name, known_capability_names()));
        }
    }
    const std::expected<VersionReq, SemverError> parsed = VersionReq::parse(raw.engine_api);
    if (parsed) {
        engine_api = *parsed;
    } else {
        problems.push_back(std::format("engine_api `{}` is not a semver requirement ({}); write e.g. \"0.1\"",
                                       raw.engine_api, parsed.error().message));
    }
    if (raw.targets.empty()) {
        problems.emplace_back(R"(targets must list at least one of "native", "wasm")");
    }
    for (auto target = raw.targets.begin(); target != raw.targets.end(); ++target) {
        if (std::find(raw.targets.begin(), target, *target) != target) {
            problems.push_back(std::format("targets lists {} twice", name_of(*target)));
        }
    }
    const bool needs_role =
        std::ranges::find(raw.requires_capabilities, "networking") != raw.requires_capabilities.end();
    if (needs_role && !raw.network_role) {
        problems.emplace_back(R"(requires `networking`, so network_role ("server", "client" or "both") is required)");
    } else if (!needs_role && raw.network_role) {
        problems.emplace_back(
            "network_role is set but requires has no `networking`; remove network_role or add the capability");
    }
    if (!raw.config_is_empty) {
        problems.emplace_back("config is a reserved placeholder and must be empty in manifest v1");
    }
}

[[nodiscard]] std::vector<Problem> about(std::string_view who, const std::vector<std::string>& messages) {
    std::vector<Problem> problems;
    problems.reserve(messages.size());
    for (const std::string& message : messages) {
        problems.push_back(Problem{.module = std::string(who), .message = message});
    }
    return problems;
}

}  // namespace

std::string_view name_of(NetworkRole role) {
    switch (role) {
        case NetworkRole::Server:
            return "Server";
        case NetworkRole::Client:
            return "Client";
        case NetworkRole::Both:
            return "Both";
    }
    return "";
}

std::string_view name_of(Target target) {
    return target == Target::Native ? "Native" : "Wasm";
}

bool is_snake_id(std::string_view text) {
    return !text.empty() && is_lower(text.front()) &&
           std::ranges::all_of(text, [](char c) { return is_lower(c) || (c >= '0' && c <= '9') || c == '_'; });
}

bool is_command_id(std::string_view text) {
    const std::size_t dot = text.find('.');
    return dot != std::string_view::npos && is_snake_id(text.substr(0, dot)) && is_snake_id(text.substr(dot + 1));
}

std::expected<Manifest, std::vector<Problem>> parse_manifest(std::string_view folder_name, std::string_view json_text) {
    const Json document = Json::parse(json_text, nullptr, false);
    if (document.is_discarded() || !document.is_object()) {
        return std::unexpected(
            about(folder_name, {"module.json is not a JSON object; fix its syntax (no comments or trailing commas)"}));
    }
    std::vector<std::string> problems;
    for (const std::string& key : repeated_keys(json_text)) {
        problems.push_back(std::format("module.json has the key `{}` twice; keep one", key));
    }
    for (const auto& item : document.items()) {
        if (std::ranges::find(known_keys, item.key()) == known_keys.end()) {
            problems.push_back(
                std::format("unknown key `{}` in module.json; remove it or fix its spelling", item.key()));
        }
    }
    RawManifest raw;
    Reader reader(document, problems);
    reader.version(raw.version);
    reader.text("id", raw.id);
    reader.text("display_name", raw.display_name);
    reader.text("summary", raw.summary);
    reader.text("plugin", raw.plugin);
    reader.list("commands", raw.commands, true);
    reader.list("actions", raw.actions, false);
    reader.list("requires", raw.requires_capabilities, true);
    reader.text("engine_api", raw.engine_api);
    reader.targets(raw.targets);
    reader.network_role(raw.network_role);
    reader.config(raw.config_is_empty);
    reader.list("conflicts", raw.conflicts, false);

    // As in Rust, a structural problem is about the folder; a meaning problem is about the id.
    std::string who(folder_name);
    VersionReq engine_api;
    // The meaning checks need every value in place; a structural problem is reported alone, as in Rust.
    if (problems.empty()) {
        who = raw.id.empty() ? who : raw.id;
        check_meaning(folder_name, raw, engine_api, problems);
    }
    if (!problems.empty()) {
        return std::unexpected(about(who, problems));
    }
    return Manifest{.package_name = std::string(folder_name),
                    .id = raw.id,
                    .display_name = raw.display_name,
                    .summary = raw.summary,
                    .plugin = raw.plugin,
                    .commands = raw.commands,
                    .actions = raw.actions,
                    .requires_capabilities = raw.requires_capabilities,
                    .engine_api = engine_api,
                    .targets = raw.targets,
                    .network_role = raw.network_role,
                    .conflicts = raw.conflicts};
}

}  // namespace retreat::modules_manifest
