#include "retreat_module_keybindings/module.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_engine_store/save_store.hpp"

namespace retreat::modules_keybindings {

namespace {

using engine_api::CommandArgs;
using engine_api::CommandResult;
using engine_api::InputKey;
using engine_api::World;

std::string joined(const std::vector<std::string>& parts) {
    std::string text;
    for (const std::string& part : parts) {
        text += text.empty() ? "" : ", ";
        text += part;
    }
    return text;
}

// One button per row, then Reset and Back.
std::vector<engine_api::UiButtonEntry> window_entries(const std::vector<KeybindingRow>& rows) {
    std::vector<engine_api::UiButtonEntry> entries;
    for (const KeybindingRow& row : rows) {
        const std::string& first = row.actions.front();
        entries.push_back(
            {.id = first, .label = row.label + ": {key:" + first + "}", .command_line = "keybindings.rebind " + first});
    }
    entries.push_back({.id = "reset", .label = "Reset to defaults", .command_line = "keybindings.reset"});
    entries.push_back({.id = "back", .label = "Back", .command_line = "keybindings.close"});
    return entries;
}

std::vector<std::string> offered_actions(World& world) {
    std::vector<std::string> actions;
    for (const KeybindingRow& row : world.resource<KeybindingsConfig>().rows) {
        actions.insert(actions.end(), row.actions.begin(), row.actions.end());
    }
    return actions;
}

std::optional<std::size_t> row_of(const KeybindingsConfig& config, const std::string& action) {
    for (std::size_t index = 0; index < config.rows.size(); ++index) {
        if (std::ranges::find(config.rows[index].actions, action) != config.rows[index].actions.end()) {
            return index;
        }
    }
    return std::nullopt;
}

std::expected<void, std::string> set_open(World& world, bool open) {
    const auto pause_panel = world.resource<KeybindingsConfig>().pause_panel;
    if (!open) {
        world.resource<engine_api::KeyCapture>().cancel();
    }
    auto& panels = world.resource<engine_api::UiPanels>();
    if (auto shown = panels.set_visible(keybindings_panel, open); !shown) {
        return shown;
    }
    if (pause_panel.has_value()) {
        return panels.set_covered(*pause_panel, open);
    }
    return {};
}

// Only over an open pause menu when the game has one.
CommandResult open_command(World& world, const CommandArgs& args) {
    if (const auto expected = args.expect_count(0); !expected) {
        return std::unexpected(expected.error());
    }
    const auto pause_panel = world.resource<KeybindingsConfig>().pause_panel;
    if (pause_panel.has_value() && !world.resource<engine_api::UiPanels>().is_visible(*pause_panel)) {
        return std::unexpected(
            args.failure("the pause menu (panel `" + *pause_panel + "`) is not open; open it first"));
    }
    if (const auto opened = set_open(world, true); !opened) {
        return std::unexpected(args.failure(opened.error()));
    }
    return engine_api::CommandOutcome::proceed();
}

CommandResult close_command(World& world, const CommandArgs& args) {
    if (const auto expected = args.expect_count(0); !expected) {
        return std::unexpected(expected.error());
    }
    if (const auto closed = set_open(world, false); !closed) {
        return std::unexpected(args.failure(closed.error()));
    }
    return engine_api::CommandOutcome::proceed();
}

// The window never outlives the pause menu under it.
void close_with_pause_menu(World& world) {
    const auto pause_panel = world.resource<KeybindingsConfig>().pause_panel;
    if (!pause_panel.has_value()) {
        return;
    }
    const auto& panels = world.resource<engine_api::UiPanels>();
    if (panels.is_visible(keybindings_panel) && !panels.is_visible(*pause_panel)) {
        if (const auto closed = set_open(world, false); !closed) {
            std::cerr << "keybindings: the window was not closed: " << closed.error() << '\n';
        }
    }
}

// The next key or mouse button becomes the key of the row that holds `action`.
CommandResult rebind_command(World& world, const CommandArgs& args) {
    if (const auto expected = args.expect_count(1); !expected) {
        return std::unexpected(expected.error());
    }
    const auto action = args.parse<std::string>(0, "action");
    if (!action) {
        return std::unexpected(action.error());
    }
    const auto& config = world.resource<KeybindingsConfig>();
    const auto row = row_of(config, *action);
    if (!row.has_value()) {
        std::vector<std::string> offered;
        offered.reserve(config.rows.size());
        for (const KeybindingRow& each : config.rows) {
            offered.push_back(each.actions.front());
        }
        return std::unexpected(args.failure("no row holds the action `" + *action + "`; rows: " + joined(offered)));
    }
    world.resource<engine_api::KeyCapture>().start(config.rows[*row].actions.front());
    return engine_api::CommandOutcome::proceed();
}

void set_keys(engine_api::InputActions& actions, const std::string& action, const std::vector<InputKey>& keys) {
    // Every row action was checked at startup.
    if (const auto set = actions.set_keys(action, keys); !set) {
        std::cerr << "keybindings: " << set.error() << '\n';
    }
}

void save_bindings(World& world) {
    Bindings bindings;
    const auto& actions = world.resource<engine_api::InputActions>();
    for (const std::string& action : offered_actions(world)) {
        bindings.emplace(action, actions.keys(action));
    }
    auto* store = world.try_resource<engine_store::SaveStore>();
    if (store == nullptr) {
        return;
    }
    if (const auto saved = store->save(keybindings_module_id, data_version, bindings_to_data(bindings)); !saved) {
        std::cerr << "keybindings: the new keys apply but were not saved: " << saved.error().message << '\n';
    }
}

// Gives the captured key to its row (and swaps the row that had it), then saves.
void apply_captured_key(World& world) {
    auto& capture = world.resource<engine_api::KeyCapture>();
    if (!capture.has_result()) {
        return;
    }
    const auto captured = capture.take_result();
    if (!captured.has_value()) {
        return;
    }
    const auto& config = world.resource<KeybindingsConfig>();
    // A capture another feature started is not ours (we start only offered actions).
    const auto changed = row_of(config, captured->first);
    if (!changed.has_value()) {
        return;
    }
    auto& actions = world.resource<engine_api::InputActions>();
    KeyRows before;
    for (const KeybindingRow& row : config.rows) {
        before.push_back(actions.keys(row.actions.front()));
    }
    const KeyRows after = rebind(before, *changed, captured->second);
    for (std::size_t index = 0; index < config.rows.size(); ++index) {
        for (const std::string& action : config.rows[index].actions) {
            set_keys(actions, action, after[index]);
        }
    }
    save_bindings(world);
}

// Every module has registered its actions and panels: check the rows and add the Settings button. A mistake is in the
// game's set-up, so start-up cannot continue.
void check_rows_and_add_button(World& world) {
    const auto& config = world.resource<KeybindingsConfig>();
    const auto& actions = world.resource<engine_api::InputActions>();
    for (const KeybindingRow& row : config.rows) {
        for (const std::string& action : row.actions) {
            if (!actions.contains(action)) {
                throw std::invalid_argument("keybindings: row `" + row.label + "` names the action `" + action +
                                            "`, which no module registered; actions: " + joined(actions.ids()));
            }
        }
    }
    if (config.pause_panel.has_value()) {
        std::optional<std::string_view> before;
        if (config.pause_before.has_value()) {
            before = *config.pause_before;
        }
        const auto added = world.resource<engine_api::UiPanels>().insert_entry(
            *config.pause_panel, before, {.id = "settings", .label = "Settings", .command_line = "keybindings.open"});
        if (!added) {
            throw std::invalid_argument("keybindings: no Settings button: " + added.error());
        }
    }
}

// Applies the saved keys over the defaults. A damaged save is reported and ignored; saved actions the game no longer
// offers are skipped.
void load_bindings(World& world) {
    const auto* store = world.try_resource<engine_store::SaveStore>();
    if (store == nullptr) {
        return;
    }
    const auto ignored = [](const std::string& why) {
        std::cerr << "keybindings: saved keys ignored, defaults apply: " << why << " (`save.delete "
                  << keybindings_module_id << "`)\n";
    };
    const auto loaded = store->load(keybindings_module_id);
    if (!loaded) {
        ignored(loaded.error().message);
        return;
    }
    if (!loaded->has_value()) {
        return;
    }
    const engine_store::SavedData& saved = **loaded;
    if (const auto readable = saved.check_not_newer_than(keybindings_module_id, data_version); !readable) {
        ignored(readable.error().message);
        return;
    }
    const auto bindings = bindings_from_data(saved.data);
    if (!bindings) {
        ignored(bindings.error());
        return;
    }
    auto& actions = world.resource<engine_api::InputActions>();
    for (const std::string& action : offered_actions(world)) {
        if (const auto found = bindings->find(action); found != bindings->end()) {
            set_keys(actions, action, found->second);
        }
    }
}

// The keys the modules declared, for every offered action.
CommandResult reset_command(World& world, const CommandArgs& args) {
    if (const auto expected = args.expect_count(0); !expected) {
        return std::unexpected(expected.error());
    }
    world.resource<engine_api::KeyCapture>().cancel();
    auto& actions = world.resource<engine_api::InputActions>();
    for (const std::string& action : offered_actions(world)) {
        set_keys(actions, action, actions.default_keys(action));
    }
    save_bindings(world);
    return engine_api::CommandOutcome::proceed();
}

CommandResult assert_command(World& world, const CommandArgs& args) {
    if (const auto expected = args.expect_count(2); !expected) {
        return std::unexpected(expected.error());
    }
    const auto action = args.parse<std::string>(0, "action");
    const auto wanted = args.parse<std::string>(1, "key");
    if (!action || !wanted) {
        return std::unexpected(!action ? action.error() : wanted.error());
    }
    std::vector<InputKey> expected_keys;
    if (*wanted != "unbound") {
        const auto key = engine_api::parse_input_key(*wanted);
        if (!key) {
            return std::unexpected(args.failure(key.error()));
        }
        expected_keys.push_back(*key);
    }
    const auto& actions = world.resource<engine_api::InputActions>();
    if (!actions.contains(*action)) {
        return std::unexpected(args.failure("no action `" + *action + "`"));
    }
    if (actions.keys(*action) != expected_keys) {
        return std::unexpected(
            args.failure("action `" + *action + "` has keys " + actions.key_names(*action) + ", expected " + *wanted));
    }
    return engine_api::CommandOutcome::proceed();
}

}  // namespace

void install_keybindings(engine_api::App& app) {
    app.world().init_resource<KeybindingsConfig>();
    const std::vector<KeybindingRow> rows = app.world().resource<KeybindingsConfig>().rows;
    if (rows.empty() || std::ranges::any_of(rows, [](const KeybindingRow& row) { return row.actions.empty(); })) {
        throw std::invalid_argument(
            "keybindings: insert a KeybindingsConfig with at least one row, each with at "
            "least one action, before install_keybindings");
    }
    engine_api::add_input_contract(app);
    engine_api::register_panel(app, {.id = std::string(keybindings_panel),
                                     .title = "Controls",
                                     .anchor = engine_api::PanelAnchor::Center,
                                     .direction = engine_api::PanelDirection::Column,
                                     .entries = window_entries(rows),
                                     .visible = false});
    app.world().init_resource<engine_api::KeyCapture>();
    engine_api::register_command(app, "keybindings.open", "keybindings.open", &open_command);
    engine_api::register_command(app, "keybindings.close", "keybindings.close", &close_command);
    engine_api::register_command(app, "keybindings.rebind", "keybindings.rebind <action>", &rebind_command);
    engine_api::register_command(app, "keybindings.reset", "keybindings.reset", &reset_command);
    engine_api::register_command(app, "assert.keybinding", "assert.keybinding <action> <key|unbound>", &assert_command);
    app.add_system(engine_api::Schedule::Startup,
                   engine_api::system_desc("keybindings.check", &check_rows_and_add_button));
    app.add_system(engine_api::Schedule::Startup,
                   engine_api::system_desc("keybindings.load", &load_bindings, {"keybindings.check"}));
    app.add_system(engine_api::Schedule::Update, engine_api::system_desc("keybindings.capture", &apply_captured_key));
    app.add_system(engine_api::Schedule::Update,
                   engine_api::system_desc("keybindings.follow_pause_menu", &close_with_pause_menu));
}

}  // namespace retreat::modules_keybindings
