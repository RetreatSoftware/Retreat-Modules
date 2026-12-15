// Pure rules of rebinding and of the saved document.
#include <algorithm>

#include "retreat_module_keybindings/module.hpp"

namespace retreat::modules_keybindings {

KeyRows rebind(const KeyRows& rows, std::size_t changed, engine_api::InputKey key) {
    const std::vector<engine_api::InputKey>& old = rows[changed];
    KeyRows result;
    result.reserve(rows.size());
    for (std::size_t index = 0; index < rows.size(); ++index) {
        if (index == changed) {
            result.push_back({key});
            continue;
        }
        std::vector<engine_api::InputKey> kept = rows[index];
        if (std::erase(kept, key) != 0) {
            for (const engine_api::InputKey given : old) {
                if (given != key && std::ranges::find(kept, given) == kept.end()) {
                    kept.push_back(given);
                }
            }
        }
        result.push_back(std::move(kept));
    }
    return result;
}

engine_store::Json bindings_to_data(const Bindings& bindings) {
    engine_store::Json data = engine_store::Json::object();
    for (const auto& [action, keys] : bindings) {
        engine_store::Json names = engine_store::Json::array();
        for (const engine_api::InputKey key : keys) {
            names.push_back(std::string(engine_api::input_key_name(key)));
        }
        data[action] = std::move(names);
    }
    return data;
}

std::expected<Bindings, std::string> bindings_from_data(const engine_store::Json& data) {
    if (!data.is_object()) {
        return std::unexpected("the data is not an object: " + engine_store::write_json_text(data));
    }
    Bindings bindings;
    for (const auto& [action, names] : data.items()) {
        if (!names.is_array()) {
            return std::unexpected("`" + action +
                                   "` is not a list of key names: " + engine_store::write_json_text(names));
        }
        std::vector<engine_api::InputKey> keys;
        for (const engine_store::Json& name : names) {
            if (!name.is_string()) {
                return std::unexpected("`" + action + "` holds a non-text key: " + engine_store::write_json_text(name));
            }
            const auto key = engine_api::parse_input_key(name.get<std::string>());
            if (!key) {
                return std::unexpected(key.error());
            }
            keys.push_back(*key);
        }
        bindings.emplace(action, std::move(keys));
    }
    return bindings;
}

}  // namespace retreat::modules_keybindings
