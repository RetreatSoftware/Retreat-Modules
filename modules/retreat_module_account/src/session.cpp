// Sessions: who is logged in as which account, as shared state on `account/<player>`.
#include <format>
#include <iostream>

#include "internal.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/tick_messages.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_module_account/module.hpp"
#include "retreat_module_account/records.hpp"

namespace retreat::modules_account {

namespace {

namespace api = engine_api;

// The contract has no logger; stderr, as in the contract's own sources.
void warn(const std::string& message) {
    std::cerr << "warning: " << message << '\n';
}

[[nodiscard]] bool is_live(api::World& world, api::Entity entity) {
    return !world.has<api::RetiredEntity>(entity) && !world.has<api::RemoveNetEntity>(entity);
}

// Gives `session` its entity. Not `spawn_named`: a session removed a moment ago (a sign out, then a login of the same
// player) may still hold the name, and every lookup here skips removed entities.
void spawn_session(api::World& world, AccountSession session) {
    const std::string name = session_entity_name(session.player);
    const api::Entity entity = world.spawn();
    if (const auto named = world.set_name(entity, name); !named) {
        warn(std::format("the session {} cannot be named: {}", name, named.error().message));
        world.despawn(entity);
        return;
    }
    world.add<AccountSession>(entity, std::move(session));
}

}  // namespace

const CharacterSummary* AccountSession::character(const gameplay_api::CharacterId& id) const {
    for (const CharacterSummary& listed : characters) {
        if (listed.id == id) {
            return &listed;
        }
    }
    return nullptr;
}

const CharacterSummary* AccountSession::character_named(std::string_view name) const {
    for (const CharacterSummary& listed : characters) {
        if (listed.name.size() != name.size()) {
            continue;
        }
        bool same = true;
        for (std::size_t index = 0; index < name.size(); ++index) {
            const auto lower = [](char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; };
            if (lower(listed.name[index]) != lower(name[index])) {
                same = false;
                break;
            }
        }
        if (same) {
            return &listed;
        }
    }
    return nullptr;
}

std::string session_entity_name(gameplay_api::PlayerId player) {
    return std::format("account/{}", player.value);
}

namespace detail {

std::optional<api::Entity> session_of(api::World& world, gameplay_api::PlayerId player) {
    for (const api::Entity entity : world.holders_of<AccountSession>()) {
        if (is_live(world, entity) && world.get<const AccountSession>(entity).player == player) {
            return entity;
        }
    }
    return std::nullopt;
}

AccountSession session_copy(api::World& world, api::Entity entity) {
    return world.get<const AccountSession>(entity);
}

std::expected<void, std::string> open_session(api::World& world, gameplay_api::PlayerId player,
                                              gameplay_api::AccountId account) {
    if (session_of(world, player)) {
        return std::unexpected(std::format("player {} is already logged in", player.value));
    }
    const AccountConfig config = world.resource<AccountConfig>();
    const auto* store = world.try_resource<engine_store::RecordStore>();
    if (store == nullptr) {
        return std::unexpected("this app has no server records, so it cannot log anyone in");
    }
    auto characters = characters_in_world(*store, account, config.world);
    if (!characters) {
        return std::unexpected(characters.error());
    }
    spawn_session(world, AccountSession{.player = player,
                                        .account = std::move(account),
                                        .world = config.world,
                                        .characters = *std::move(characters),
                                        .playing = std::nullopt,
                                        .notice = {}});
    return {};
}

void move_sessions_of_rejoined_players(api::World& world) {
    const auto rejoined = world.resource<api::TickMessages<api::NetClientRejoined>>().read();
    for (const api::NetClientRejoined& message : rejoined) {
        const auto old = session_of(world, gameplay_api::PlayerId{.value = message.previous_client_id});
        if (!old) {
            continue;
        }
        AccountSession session = session_copy(world, *old);
        world.add<api::RemoveNetEntity>(*old);
        session.player = gameplay_api::PlayerId{.value = message.client_id};
        spawn_session(world, std::move(session));
    }
}

void open_sessions_of_joined_clients(api::World& world) {
    const auto joined = world.resource<api::TickMessages<api::NetClientJoined>>().read();
    for (const api::NetClientJoined& message : joined) {
        const gameplay_api::PlayerId player{.value = message.client_id};
        // A session moved here by a takeover in this tick is already open.
        if (session_of(world, player)) {
            continue;
        }
        std::optional<gameplay_api::AccountId> account;
        if (const auto player_id = world.resource<api::NetPlayerIds>().player_of(message.client_id)) {
            account = account_of_player_id(*player_id);
        }
        if (!account) {
            warn(std::format("account: client {} joined without a dev login; it gets no session", message.client_id));
            continue;
        }
        if (const auto opened = open_session(world, player, *std::move(account)); !opened) {
            warn(std::format("account: client {} gets no session: {}", message.client_id, opened.error()));
        }
    }
}

void close_sessions_of_left_clients(api::World& world) {
    const auto left = world.resource<api::TickMessages<api::NetClientLeft>>().read();
    for (const api::NetClientLeft& message : left) {
        if (const auto session = session_of(world, gameplay_api::PlayerId{.value = message.client_id})) {
            world.add<api::RemoveNetEntity>(*session);
        }
    }
}

}  // namespace detail

}  // namespace retreat::modules_account
