#include "retreat_module_dungeon_chests/module.hpp"

#include <algorithm>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/gate.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/item_roll.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/loot.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/progression.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_gameplay_api/time.hpp"

namespace retreat::modules_dungeon_chests {

namespace {

namespace api = engine_api;

// The contract has no logger; stderr, as in the contract's own sources.
void log_error(const std::string& message) {
    std::cerr << "error: dungeon_chests: " << message << '\n';
}

[[nodiscard]] const ChestKind* find_kind(const DungeonChestsConfig& config, const std::string& id) {
    const auto found = std::ranges::find_if(config.kinds, [&](const ChestKind& kind) { return kind.id == id; });
    return found == config.kinds.end() ? nullptr : &*found;
}

// A new roll of `kind`'s loot table (empty, with an error, when the table is unknown).
std::vector<gameplay_api::GridItem> roll(api::World& world, const ChestKind& kind) {
    const auto& tables = world.resource<gameplay_api::LootTables>();
    const gameplay_api::LootTable* table = tables.table(kind.loot_table);
    if (table == nullptr) {
        log_error("kind `" + kind.id + "` names unknown loot table `" + kind.loot_table + "`");
        return {};
    }
    gameplay_api::SimulationDice dice(world.resource<api::SimulationRng>());
    return gameplay_api::roll_loot(world.resource<gameplay_api::GridItemCatalog>(), tables, *table, kind.item_level,
                                   dice);
}

struct FoundChest {
    api::Entity pile{};
    DungeonChest chest;
};

// The live chests, in spot order.
std::vector<FoundChest> chests(api::World& world) {
    std::vector<FoundChest> found;
    for (const api::Entity entity : world.holders_of<DungeonChest>()) {
        if (world.has<api::RetiredEntity>(entity) || world.has<api::RemoveNetEntity>(entity)) {
            continue;
        }
        found.push_back({.pile = entity, .chest = world.get<DungeonChest>(entity)});
    }
    std::ranges::stable_sort(found, {}, [](const FoundChest& entry) { return entry.chest.spot; });
    return found;
}

// A chest fills again: new items, a new fill, experience can be had again.
void refill(api::World& world, const FoundChest& entry, const ChestKind& kind) {
    DungeonChest chest = entry.chest;
    gameplay_api::set_loot_pile_contents(world, entry.pile, roll(world, kind));
    ++chest.fills;
    chest.xp_given_to.clear();
    chest.refill_in.reset();
    world.add<DungeonChest>(entry.pile, std::move(chest));
}

// Every chest spot has its chest (authoritative machine).
void place_chests(api::World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    const std::vector<gameplay_api::ChestSpot> spots = world.resource<gameplay_api::ChestSpots>().spots;
    if (spots.empty()) {
        return;
    }
    std::vector<std::string> placed;
    for (const auto& entry : chests(world)) {
        placed.push_back(entry.chest.spot);
    }
    const DungeonChestsConfig config = world.resource<DungeonChestsConfig>();
    for (const auto& spot : spots) {
        if (std::ranges::find(placed, spot.name) != placed.end()) {
            continue;
        }
        const ChestKind* kind = find_kind(config, spot.kind);
        if (kind == nullptr) {
            log_error("spot `" + spot.name + "` names kind `" + spot.kind +
                      "`, which DungeonChestsConfig::kinds lacks");
            continue;
        }
        auto items = roll(world, *kind);
        const api::Entity pile = gameplay_api::spawn_loot_pile(
            world, chest_pile_name(spot.name), kind->title, gameplay_api::LootLook::Chest, config.reach,
            {spot.feet.x, spot.feet.y + 0.4F, spot.feet.z}, std::move(items));
        world.add<DungeonChest>(
            pile, DungeonChest{.spot = spot.name, .kind = kind->id, .fills = 1, .xp_given_to = {}, .refill_in = {}});
    }
}

// Each character's first opening of a fill gives it experience; the first opening of a fill starts the refill timer.
void reward_openings(api::World& world) {
    const auto opened = gameplay_api::read_messages<gameplay_api::LootPileOpened>(world);
    const DungeonChestsConfig config = world.resource<DungeonChestsConfig>();
    const auto timestep = world.resource<api::FixedTime>().timestep_ns();
    for (const auto& opening : opened) {
        auto* held = world.try_get<DungeonChest>(opening.pile);
        if (held == nullptr) {
            continue;
        }
        DungeonChest chest = *held;
        const ChestKind* kind = find_kind(config, chest.kind);
        if (kind == nullptr) {
            continue;
        }
        if (!chest.refill_in) {
            chest.refill_in =
                std::max<std::uint32_t>(gameplay_api::ticks_from_seconds(kind->refill_seconds, timestep), 1);
        }
        const auto* playing = world.try_get<const gameplay_api::PlayingCharacter>(opening.body);
        if (playing != nullptr) {
            const gameplay_api::CharacterId character = playing->id;
            if (std::ranges::find(chest.xp_given_to, character) == chest.xp_given_to.end()) {
                chest.xp_given_to.push_back(character);
                if (kind->xp > 0) {
                    gameplay_api::write_message(
                        world, gameplay_api::XpAwarded{
                                   .body = opening.body, .amount = kind->xp, .source = gameplay_api::XpSource::Chest});
                }
            }
        }
        world.add<DungeonChest>(opening.pile, std::move(chest));
    }
}

// Refill timers run; a chest whose timer ran out fills again once nobody has it open.
void refill_chests(api::World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    const DungeonChestsConfig config = world.resource<DungeonChestsConfig>();
    for (auto& entry : chests(world)) {
        if (!entry.chest.refill_in) {
            continue;
        }
        const auto* shown = world.try_get<const gameplay_api::LootPile>(entry.pile);
        const bool open = shown != nullptr && shown->opened_by.has_value();
        if (*entry.chest.refill_in > 0) {
            --*entry.chest.refill_in;
            world.add<DungeonChest>(entry.pile, entry.chest);
        } else if (!open) {
            const ChestKind* kind = find_kind(config, entry.chest.kind);
            if (kind != nullptr) {
                refill(world, entry, *kind);
            } else {
                world.add<DungeonChest>(entry.pile, entry.chest);
            }
        } else {
            world.add<DungeonChest>(entry.pile, entry.chest);
        }
    }
}

// A dungeon was reset: each of its chests fills again now (authoritative machine).
void refill_reset_dungeons(api::World& world) {
    const auto resets = gameplay_api::read_messages<gameplay_api::DungeonReset>(world);
    if (!gameplay_api::is_authority(world) || resets.empty()) {
        return;
    }
    const gameplay_api::MapAreas areas = world.resource<gameplay_api::MapAreas>();
    const std::vector<gameplay_api::ChestSpot> spots = world.resource<gameplay_api::ChestSpots>().spots;
    const DungeonChestsConfig config = world.resource<DungeonChestsConfig>();
    for (const auto& entry : chests(world)) {
        const ChestKind* kind = find_kind(config, entry.chest.kind);
        if (kind == nullptr) {
            continue;
        }
        const auto spot = std::ranges::find_if(
            spots, [&](const gameplay_api::ChestSpot& candidate) { return candidate.name == entry.chest.spot; });
        if (spot == spots.end()) {
            continue;
        }
        const gameplay_api::Area* area = areas.at(spot->feet);
        if (area == nullptr || std::ranges::none_of(resets, [&](const gameplay_api::DungeonReset& reset) {
                return reset.area == area->id;
            })) {
            continue;
        }
        refill(world, entry, *kind);
    }
}

// `chests.refill_now`: every chest waiting for a refill gets it in this tick.
api::CommandResult refill_now_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    for (auto& entry : chests(world)) {
        if (entry.chest.refill_in) {
            entry.chest.refill_in = 0;
            world.add<DungeonChest>(entry.pile, entry.chest);
        }
    }
    return api::CommandOutcome::proceed();
}

// `assert.chest_refills <spot> <fills>`.
api::CommandResult assert_fills_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto spot = args.parse<std::string>(0, "spot");
    if (!spot) {
        return std::unexpected(spot.error());
    }
    const auto expected = args.parse<std::uint32_t>(1, "fills");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    for (const auto& entry : chests(world)) {
        if (entry.chest.spot != *spot) {
            continue;
        }
        if (entry.chest.fills != *expected) {
            return std::unexpected(args.failure("the chest was filled " + std::to_string(entry.chest.fills) +
                                                " times, expected " + std::to_string(*expected)));
        }
        return api::CommandOutcome::proceed();
    }
    return std::unexpected(args.failure("there is no chest at spot `" + *spot + "`"));
}

}  // namespace

std::string chest_pile_name(const std::string& spot) {
    return "chest_" + spot;
}

void install_dungeon_chests(api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    app.world().init_resource<DungeonChestsConfig>();
    api::register_command(app, "chests.refill_now", "chests.refill_now", &refill_now_command);
    api::register_command(app, "assert.chest_refills", "assert.chest_refills <spot> <fills>", &assert_fills_command);
    app.add_system(api::Schedule::FixedUpdate, api::system_desc("dungeon_chests.place_chests", &place_chests, {}, {},
                                                                {std::string(gameplay_api::gameplay_act_set)}));
    app.add_system(api::Schedule::FixedUpdate, api::system_desc("dungeon_chests.reward_openings", &reward_openings, {},
                                                                {}, {std::string(gameplay_api::gameplay_pickup_set)}));
    app.add_system(api::Schedule::FixedUpdate, api::system_desc("dungeon_chests.refill_chests", &refill_chests, {}, {},
                                                                {std::string(gameplay_api::gameplay_drops_set)}));
    app.add_system(
        api::Schedule::FixedUpdate,
        api::system_desc("dungeon_chests.refill_reset_dungeons", &refill_reset_dungeons,
                         {"dungeon_chests.refill_chests"}, {}, {std::string(gameplay_api::gameplay_drops_set)}));
}

}  // namespace retreat::modules_dungeon_chests
