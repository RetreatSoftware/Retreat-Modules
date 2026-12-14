#include "retreat_gameplay_api/contract.hpp"

#include <expected>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/intangible.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/attack_timing.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/damage.hpp"
#include "retreat_gameplay_api/economy.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/gate.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/interaction.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/kill_log.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/loot.hpp"
#include "retreat_gameplay_api/match_state.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/progression.hpp"
#include "retreat_gameplay_api/projectile.hpp"
#include "retreat_gameplay_api/readouts.hpp"
#include "retreat_gameplay_api/roster.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_gameplay_api/score.hpp"
#include "retreat_gameplay_api/shown_actions.hpp"
#include "retreat_gameplay_api/shown_equipment.hpp"
#include "retreat_gameplay_api/social.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_gameplay_api/stats.hpp"
#include "retreat_gameplay_api/wallet.hpp"
#include "retreat_gameplay_api/weapon.hpp"

namespace retreat::gameplay_api {

namespace {

struct GameplayContractDeclared {};

template <class Result>
void require_valid(std::string_view what, const Result& result) {
    if (!result) {
        throw engine_api::FatalError(std::format("invalid {}: {}", what, result.error().message));
    }
}

void require_none(std::string_view what, const std::vector<std::string>& problems) {
    if (problems.empty()) {
        return;
    }
    std::string text = std::format("invalid {}:", what);
    for (const std::string& problem : problems) {
        text += '\n';
        text += problem;
    }
    throw engine_api::FatalError(text);
}

// The game's data, checked before a module builds on it.
void validate_game_data(engine_api::World& world) {
    if (const auto* roster = world.try_resource<PlayerRoster>()) {
        require_valid("PlayerRoster", roster->validate());
    }
    if (const auto* timing = world.try_resource<AttackTiming>()) {
        require_valid("AttackTiming", timing->validate());
    }
    if (const auto* catalog = world.try_resource<ItemCatalog>()) {
        require_valid("ItemCatalog", catalog->validate());
    }
    if (const auto* catalog = world.try_resource<GridItemCatalog>()) {
        require_none("GridItemCatalog", catalog->problems());
    }
    if (const auto* abilities = world.try_resource<AbilityCatalog>()) {
        std::vector<std::string> problems = abilities->problems();
        if (const auto* classes = world.try_resource<ClassCatalog>()) {
            for (std::string& problem : classes->problems(*abilities)) {
                problems.push_back(std::move(problem));
            }
        }
        require_none("class or ability data", problems);
    }
    if (const auto* tables = world.try_resource<LootTables>()) {
        if (const auto* catalog = world.try_resource<GridItemCatalog>()) {
            require_none("LootTables", tables->problems(*catalog));
        }
    }
    if (const auto* size = world.try_resource<CharacterSize>()) {
        require_valid("CharacterSize", size->validate());
    }
}

template <class... T>
void register_states(engine_api::World& world) {
    (engine_api::register_net_state<T>(world), ...);
}

template <class... T>
void add_messages(engine_api::App& app) {
    (add_message<T>(app), ...);
}

template <class... T>
void init_resources(engine_api::World& world) {
    (static_cast<void>(world.init_resource<T>()), ...);
}

}  // namespace

void add_gameplay_contract(engine_api::App& app) {
    engine_api::add_net_contract(app);
    engine_api::World& world = app.world();
    validate_game_data(world);
    if (world.try_resource<GameplayContractDeclared>() != nullptr) {
        return;
    }
    world.init_resource<GameplayContractDeclared>();
    engine_api::add_input_contract(app);
    engine_api::add_sound_contract(app);
    // The engine's own shared state that contract entities carry (Rust's networking contract brought these).
    register_states<engine_api::NetPose, engine_api::Intangible>(world);

    register_states<PlayerId, Health, MatchState, Scoreboard, LookAngles, RespawnTimer, Weapons, KillLog, Inventory,
                    LastPickup, PlayingCharacter, InArea, GridItem, ItemPlace, ItemContainer, CharacterLevel,
                    ItemNotice, Wallet, CharacterStats, ActiveBuffs, CombatFaction, Guard, ForcedMotion, Vitals,
                    Sprinting, StopSprint, AttackSlow, HitStun, CharacterProgress, KnownAbilities, LootPile, Projectile,
                    Protection, EntryGate, Channel, ChannelNotice, Lingering, MapMarker, Announcement, AbilityCooldowns,
                    PartyMember, ShopPrice, ContainerFooter, ShownActions, ShownEquipment>(world);
    add_messages<ShopTakeRequested, AttackStarted, ReviveRequested, BossDefeated, DungeonReset, HitRequested,
                 HitApplied, CombatantDied, XpAwarded, LootPileOpened, CharacterEntered, CharacterLeft, GrantRequested,
                 ItemsLost, HealRequested, PlayerFired, DamageRequested, DamageApplied, PlayerDied, PlayerRespawned,
                 MatchEnded, MatchRestarted>(app);
    init_resources<ClosedDungeons, GameWorld, AttackTiming, ReadoutsCovered, EntryPortalSpots, DungeonEntrances,
                   ExtractionSpots, MonsterSpots, ChestSpots, ClassCatalog, AbilityCatalog, LootTables, GridItemCatalog,
                   ServiceSpots, MapAreas, ItemCatalog, PlayerRoster, CharacterSize, SoloPlayer, SpawnPoints,
                   PickupSpots>(world);

    // The sets run in order, after the tick's input.
    std::string_view previous = engine_api::input_actions_set;
    for (const std::string_view set : gameplay_sets) {
        app.declare_set(engine_api::Schedule::FixedUpdate,
                        engine_api::set_desc(std::string(set), {std::string(previous)}));
        previous = set;
    }
    app.add_system(engine_api::Schedule::FixedLast,
                   engine_api::system_desc(std::string(gameplay_clear_messages_system), [](engine_api::World& tick) {
                       for (const auto& [name, clear] : tick.resource<MessageRegistry>().clears) {
                           clear(tick);
                       }
                   }));
}

}  // namespace retreat::gameplay_api
