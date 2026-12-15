#include "retreat_module_account/module.hpp"

#include <format>
#include <memory>

#include "internal.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/schedule.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/schedule.hpp"

namespace retreat::modules_account {

std::expected<void, std::string> AccountConfig::validate() const {
    if (!engine_store::is_valid_record_segment(world)) {
        return std::unexpected(std::format("world `{}` must be lowercase letters, digits, `_` and `-`", world));
    }
    if (max_characters < 1 || max_characters > most_characters_per_world) {
        return std::unexpected(
            std::format("max_characters must be 1 to {}, got {}", most_characters_per_world, max_characters));
    }
    if (name_length.shortest == 0 || name_length.longest < name_length.shortest || name_length.longest > 32) {
        return std::unexpected(std::format("name_length must be within 1 to 32 characters, got {}..={}",
                                           name_length.shortest, name_length.longest));
    }
    return {};
}

void install_account(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    engine_api::World& world = app.world();
    world.init_resource<AccountConfig>();
    if (const auto valid = world.resource<AccountConfig>().validate(); !valid) {
        throw engine_api::FatalError("invalid AccountConfig: " + valid.error());
    }
    const AccountConfig config = world.resource<AccountConfig>();
    // The contract's world id, for modules that keep records per world (corpses).
    world.insert_resource(gameplay_api::GameWorld{.id = config.world});
    // The server lets a client in by its login name; a client says hello only with one.
    world.insert_resource(engine_api::NetIdentity{.check = std::make_unique<DevNameLogin>(config.name_length)});
    world.insert_resource(engine_api::NetClientIdentity{.wait_for_token = true, .token = std::nullopt});
    engine_api::register_net_state<AccountSession>(world);
    world.init_resource<detail::AccountPicker>();
    engine_api::register_command(app, "account.login", "account.login <name>", &detail::login_command);
    engine_api::register_command(app, "account.world", "account.world <world>", &detail::world_command);
    engine_api::register_command(app, "account.create", "account.create <character name>", &detail::create_command);
    engine_api::allow_client_command(app, "account.create");
    engine_api::register_command(app, "account.play", "account.play <character id>", &detail::play_command);
    engine_api::allow_client_command(app, "account.play");
    engine_api::register_command(app, "account.logout", "account.logout", &detail::logout_command);
    engine_api::register_command(app, "account.sign_out", "account.sign_out", &detail::sign_out_command);
    engine_api::allow_client_command(app, "account.logout");
    engine_api::register_command(app, "account.delete", "account.delete <character id>", &detail::delete_command);
    engine_api::allow_client_command(app, "account.delete");
    engine_api::register_command(app, "account.pick_next", "account.pick_next", &detail::pick_next_command);
    engine_api::register_command(app, "account.pick_previous", "account.pick_previous", &detail::pick_previous_command);
    engine_api::register_command(app, "account.play_picked", "account.play_picked", &detail::play_picked_command);
    engine_api::register_command(app, "account.delete_picked", "account.delete_picked", &detail::delete_picked_command);
    engine_api::register_command(app, "assert.account_characters",
                                 "assert.account_characters <player|me> [character names...]",
                                 &detail::assert_characters_command);
    engine_api::register_command(app, "assert.account_playing",
                                 "assert.account_playing <player|me> <character name|nobody>",
                                 &detail::assert_playing_command);
    engine_api::register_command(app, "assert.account_played", "assert.account_played <character name> <yes|no>",
                                 &detail::assert_played_command);
    engine_api::register_command(app, "account.toggle_pause_menu", "account.toggle_pause_menu",
                                 &detail::toggle_pause_menu_command);
    engine_api::register_action(app, {.id = "account_pause_menu",
                                      .command_line = "account.toggle_pause_menu",
                                      .default_keys = {engine_api::InputKey::Escape}});
    engine_api::register_command(app, "account.show_notice", "account.show_notice <text...>",
                                 &detail::show_notice_command);
    engine_api::register_command(app, "assert.account_screen",
                                 "assert.account_screen <login|joining|characters|playing>",
                                 &detail::assert_screen_command);
    detail::register_screens(app, config);
    // In this order, before the spawn module reads this tick's `CharacterEntered` (it runs in `Act`).
    const std::string act(gameplay_api::gameplay_act_set);
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("account.move_sessions_of_rejoined_players",
                                           &detail::move_sessions_of_rejoined_players, {}, {act}));
    app.add_system(
        engine_api::Schedule::FixedUpdate,
        engine_api::system_desc("account.open_sessions_of_joined_clients", &detail::open_sessions_of_joined_clients,
                                {"account.move_sessions_of_rejoined_players"}, {act}));
    app.add_system(
        engine_api::Schedule::FixedUpdate,
        engine_api::system_desc("account.close_sessions_of_left_clients", &detail::close_sessions_of_left_clients,
                                {"account.open_sessions_of_joined_clients"}, {act}));
    app.add_system(engine_api::Schedule::Update, engine_api::system_desc("account.show_screen", &detail::show_screen));
}

}  // namespace retreat::modules_account
