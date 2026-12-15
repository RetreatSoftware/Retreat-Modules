// Key bindings: the "Controls" window of the pause menu. One button per row of KeybindingsConfig::rows shows the row's
// keys; pressing it makes the next key or mouse button the row's key (Escape cancels; a key another row has is swapped,
// rebind). "Reset to defaults" restores the keys the modules declared.
//
// Which actions are offered is the game's choice (debug and menu actions stay out). A row may hold several actions that
// always share their keys (one interact key for loot and portals).
//
// Pause menu: with KeybindingsConfig::pause_panel set, this module adds a "Settings" button to that panel (another
// module's) and covers it while the window is open; if the pause menu goes away (Escape, log out) the window closes
// with it. The button is added, and every row's actions checked, when the Startup schedule runs: by then every module
// has registered its actions and panels.
//
// Saved on this machine (SaveStore, module id `keybindings`), loaded at startup. Bindings are local input: nothing is
// sent to a server.
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/input_key.hpp"
#include "retreat_engine_store/json_text.hpp"

namespace retreat::modules_keybindings {

inline constexpr std::string_view keybindings_panel = "keybindings";
// The id this module saves under.
inline constexpr std::string_view keybindings_module_id = "keybindings";
// The data version this module writes and the newest it can read.
inline constexpr std::uint32_t data_version = 1;

// One line of the window.
struct KeybindingRow {
    std::string label{};  // what the player reads (`Move forward`)
    // The input actions this line rebinds together (at least one); the first names the line's button and shows its
    // keys.
    std::vector<std::string> actions{};
};

// What the game offers for rebinding (a resource). Insert it before install_keybindings.
struct KeybindingsConfig {
    std::vector<KeybindingRow> rows{};
    std::optional<std::string> pause_panel{};   // the pause menu to put the "Settings" button in
    std::optional<std::string> pause_before{};  // the entry of pause_panel the button goes before (else at the end)
};

using KeyRows = std::vector<std::vector<engine_api::InputKey>>;
using Bindings = std::map<std::string, std::vector<engine_api::InputKey>>;

// The keys of every row after row `changed` got `key`. The changed row has exactly `key`. A row that already had `key`
// swaps: it loses `key` and gets the changed row's old keys, so one key never silently drives two rows and no row is
// left without a key by accident.
[[nodiscard]] KeyRows rebind(const KeyRows& rows, std::size_t changed, engine_api::InputKey key);

// The saved data: {"<action>": ["W", ...]}.
[[nodiscard]] engine_store::Json bindings_to_data(const Bindings& bindings);

// Reads bindings_to_data back; the error says what is wrong.
[[nodiscard]] std::expected<Bindings, std::string> bindings_from_data(const engine_store::Json& data);

// Throws std::invalid_argument without a KeybindingsConfig that has rows with actions.
void install_keybindings(engine_api::App& app);

}  // namespace retreat::modules_keybindings
