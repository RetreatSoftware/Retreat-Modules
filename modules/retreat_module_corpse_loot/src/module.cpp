#include "retreat_module_corpse_loot/module.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <expected>
#include <format>
#include <iostream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/gate.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/loot.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_gameplay_api/time.hpp"

namespace retreat::modules_corpse_loot {

namespace {

using engine_api::CommandArgs;
using engine_api::CommandOutcome;
using engine_api::CommandResult;
using engine_api::Entity;
using engine_api::World;
using engine_store::Json;
using engine_store::RecordKey;

// The data version of a corpse's description record.
constexpr std::uint32_t info_version = 1;

// The world whose corpses were brought back from the records (they are read again when the server's world changes,
// `account.world`).
struct RestoredWorld {
    std::optional<std::string> world;
};

// The contract has no logger; stderr, as in the contract's own sources.
void log_error(const std::string& message) {
    std::cerr << "error: " << message << '\n';
}

[[nodiscard]] bool is_live(World& world, Entity entity) {
    return !world.has<engine_api::RetiredEntity>(entity) && !world.has<engine_api::RemoveNetEntity>(entity);
}

// The live corpse piles, by name.
std::vector<Entity> live_corpses(World& world) {
    std::vector<Entity> found;
    for (const Entity entity : world.holders_of<Corpse>()) {
        if (is_live(world, entity)) {
            found.push_back(entity);
        }
    }
    std::ranges::sort(found, {}, [&world](Entity entity) { return std::string(world.name_of(entity).value_or("")); });
    return found;
}

std::expected<void, std::string> make_corpse(World& world, const gameplay_api::PlayingCharacter& playing,
                                             gameplay_api::Vec3 center) {
    const CorpseLootConfig config = world.resource<CorpseLootConfig>();
    const gameplay_api::Vec3 feet = world.resource<gameplay_api::CharacterSize>().feet(center);
    const auto uids = gameplay_api::allocate_item_uids(world, 1);
    if (!uids) {
        return std::unexpected(uids.error().message);
    }
    const std::uint64_t id = (*uids)[0].value;
    const std::string owner = corpse_record_owner(world.resource<gameplay_api::GameWorld>());
    const RecordKey items_key{.owner = owner, .part = std::format("c{}", id)};
    const RecordKey info_key{.owner = owner, .part = std::format("c{}-info", id)};
    const std::string title = std::format("{}'s corpse", playing.name);
    // The description first: a corpse record without one is never read back, so its items would be lost; a description
    // without items is skipped.
    if (auto* store = world.try_resource<engine_store::RecordStore>()) {
        engine_store::RecordBatch batch;
        batch.put(info_key, info_version,
                  Json::object({{"title", title},
                                {"feet", Json::array({static_cast<double>(feet.x), static_cast<double>(feet.y),
                                                      static_cast<double>(feet.z)})}}));
        if (const auto written = store->write(batch); !written) {
            return std::unexpected("its description cannot be saved: " + written.error().message);
        }
    }
    std::vector<gameplay_api::ContainerId> sources;
    for (const gameplay_api::ContainerKind kind : gameplay_api::container_kinds) {
        if (gameplay_api::is_carried(kind)) {
            sources.push_back(gameplay_api::container_id(kind, playing.id));
        }
    }
    auto items = gameplay_api::pack_into_record(world, sources, items_key);
    if (!items) {
        return std::unexpected(items.error().message);
    }
    const Entity pile = gameplay_api::spawn_loot_pile(
        world, corpse_pile_name(id), title, gameplay_api::LootLook::Corpse, config.reach, feet, std::move(*items));
    world.add<gameplay_api::LootPileRecord>(pile, gameplay_api::LootPileRecord{.key = items_key});
    world.add<Corpse>(
        pile, Corpse{.items = items_key,
                     .info = info_key,
                     .ticks_left = std::max<std::uint32_t>(
                         1, gameplay_api::ticks_from_seconds(config.lifetime_seconds,
                                                             world.resource<engine_api::FixedTime>().timestep_ns()))});
    return {};
}

// Every player who died this tick leaves a corpse (see the module docs).
void make_corpses(World& world) {
    const auto died = gameplay_api::read_messages<gameplay_api::CombatantDied>(world);
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    for (const gameplay_api::CombatantDied& death : died) {
        if (death.faction != gameplay_api::CombatFaction::player()) {
            continue;
        }
        const auto* playing = world.try_get<const gameplay_api::PlayingCharacter>(death.victim);
        if (playing == nullptr) {
            continue;
        }
        const gameplay_api::PlayingCharacter character = *playing;
        if (const auto made = make_corpse(world, character, death.position); !made) {
            log_error(std::format("corpse_loot: {} left no corpse: {}", character.id.value, made.error()));
        }
    }
}

// A dungeon was reset: its corpses end in this tick (`age_corpses` removes them).
void end_in_reset_dungeons(World& world) {
    const auto resets = gameplay_api::read_messages<gameplay_api::DungeonReset>(world);
    if (!gameplay_api::is_authority(world) || resets.empty()) {
        return;
    }
    const gameplay_api::MapAreas& areas = world.resource<gameplay_api::MapAreas>();
    for (const Entity entity : live_corpses(world)) {
        const auto* pose = world.try_get<const engine_api::NetPose>(entity);
        if (pose == nullptr) {
            continue;
        }
        const gameplay_api::Area* area = areas.at(pose->translation);
        if (area != nullptr && std::ranges::any_of(resets, [area](const gameplay_api::DungeonReset& reset) {
                return reset.area == area->id;
            })) {
            world.get<Corpse>(entity).ticks_left = 1;
        }
    }
}

// Corpses count down; at the end the corpse and its records are gone.
void age_corpses(World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    for (const Entity entity : live_corpses(world)) {
        auto& corpse = world.get<Corpse>(entity);
        if (corpse.ticks_left > 1) {
            corpse.ticks_left -= 1;
            continue;
        }
        if (auto* store = world.try_resource<engine_store::RecordStore>()) {
            engine_store::RecordBatch batch;
            batch.remove(corpse.items);
            batch.remove(corpse.info);
            if (const auto written = store->write(batch); !written) {
                log_error(std::format("corpse_loot: {} cannot be removed from the records: {}",
                                      world.name_of(entity).value_or(""), written.error().message));
                continue;
            }
        }
        world.add<engine_api::RemoveNetEntity>(entity);
    }
}

std::expected<void, std::string> restore_corpse(World& world, const std::string& owner, const std::string& items_part,
                                                const std::string& info_part) {
    const CorpseLootConfig config = world.resource<CorpseLootConfig>();
    const RecordKey items_key{.owner = owner, .part = items_part};
    const RecordKey info_key{.owner = owner, .part = info_part};
    const auto& store = world.resource<engine_store::RecordStore>();
    const auto info = store.read(info_key);
    if (!info) {
        return std::unexpected(info.error().message);
    }
    if (!info->has_value()) {
        return std::unexpected("its description is gone");
    }
    const auto items = store.read(items_key);
    if (!items) {
        return std::unexpected(items.error().message);
    }
    if (!items->has_value()) {
        // Died while the description was written, before the items moved: nothing was lost.
        return {};
    }
    std::uint64_t id = 0;
    const std::string digits = items_part.starts_with('c') ? items_part.substr(1) : items_part;
    const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), id);
    if (parsed.ec != std::errc{} || parsed.ptr != digits.data() + digits.size()) {
        return std::unexpected(std::format("`{}` is not a corpse record name", items_part));
    }
    const Json& data = (*info)->data;
    std::string title = "Corpse";
    if (const auto found = data.find("title"); found != data.end() && found->is_string()) {
        title = found->get<std::string>();
    }
    const auto feet_array = data.find("feet");
    if (feet_array == data.end() || !feet_array->is_array() || feet_array->size() < 3) {
        return std::unexpected("its place cannot be read");
    }
    std::array<float, 3> coordinates{};
    for (std::size_t index = 0; index < 3; ++index) {
        if (!(*feet_array)[index].is_number()) {
            return std::unexpected("its place cannot be read");
        }
        coordinates[index] = static_cast<float>((*feet_array)[index].get<double>());
    }
    const auto placed = gameplay_api::items_from_record((*items)->data, gameplay_api::ContainerId{});
    if (!placed) {
        return std::unexpected(placed.error().message);
    }
    std::vector<gameplay_api::GridItem> contents;
    for (const gameplay_api::PlacedItem& each : *placed) {
        contents.push_back(each.item);
    }
    const Entity pile = gameplay_api::spawn_loot_pile(
        world, corpse_pile_name(id), title, gameplay_api::LootLook::Corpse, config.reach,
        gameplay_api::Vec3{coordinates[0], coordinates[1], coordinates[2]}, std::move(contents));
    world.add<gameplay_api::LootPileRecord>(pile, gameplay_api::LootPileRecord{.key = items_key});
    world.add<Corpse>(
        pile, Corpse{.items = items_key,
                     .info = info_key,
                     .ticks_left = std::max<std::uint32_t>(
                         1, gameplay_api::ticks_from_seconds(config.lifetime_seconds,
                                                             world.resource<engine_api::FixedTime>().timestep_ns()))});
    return {};
}

// Brings back this world's corpses from the records (at startup and when the world changes).
void restore_corpses(World& world) {
    if (!gameplay_api::is_authority(world) || !world.has_resource<engine_store::RecordStore>()) {
        return;
    }
    const std::string current = world.resource<gameplay_api::GameWorld>().id;
    auto& restored = world.resource<RestoredWorld>();
    if (restored.world == current) {
        return;
    }
    restored.world = current;
    // Corpses of the world this server was before (none in practice: a server picks its world before anyone plays)
    // leave the world; their records stay.
    for (const Entity entity : live_corpses(world)) {
        world.add<engine_api::RemoveNetEntity>(entity);
    }
    const std::string owner = corpse_record_owner(world.resource<gameplay_api::GameWorld>());
    const auto parts = world.resource<engine_store::RecordStore>().parts(owner);
    if (!parts) {
        log_error(std::format("corpse_loot: the corpses of {} cannot be listed: {}", owner, parts.error().message));
        return;
    }
    for (const std::string& part : *parts) {
        if (!part.ends_with("-info")) {
            continue;
        }
        const std::string items_part = part.substr(0, part.size() - 5);
        if (const auto back = restore_corpse(world, owner, items_part, part); !back) {
            log_error(std::format("corpse_loot: corpse {} {} cannot come back: {}", owner, items_part, back.error()));
        }
    }
}

// `assert.corpses <count>`: this machine sees exactly this many corpses.
CommandResult assert_corpses_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::uint32_t>(0, "count");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    std::size_t found = 0;
    for (const Entity entity : world.holders_of<gameplay_api::LootPile>()) {
        if (is_live(world, entity) &&
            world.get<const gameplay_api::LootPile>(entity).look == gameplay_api::LootLook::Corpse) {
            found += 1;
        }
    }
    if (found == *expected) {
        return CommandOutcome::proceed();
    }
    return std::unexpected(args.failure(std::format("{} corpses are seen, expected {}", found, *expected)));
}

}  // namespace

std::string corpse_record_owner(const gameplay_api::GameWorld& world) {
    return "corpses/" + world.id;
}

std::string corpse_pile_name(std::uint64_t id) {
    return std::format("corpse_{}", id);
}

void install_corpse_loot(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    const CorpseLootConfig config = app.world().init_resource<CorpseLootConfig>();
    if (!(std::isfinite(config.lifetime_seconds) && config.lifetime_seconds > 0.0F)) {
        throw engine_api::FatalError("invalid CorpseLootConfig: lifetime_seconds must be more than 0");
    }
    if (!(std::isfinite(config.reach) && config.reach > 0.0F)) {
        throw engine_api::FatalError("invalid CorpseLootConfig: reach must be more than 0");
    }
    app.world().init_resource<RestoredWorld>();
    engine_api::register_command(app, "assert.corpses", "assert.corpses <count>", &assert_corpses_command);
    const std::vector<std::string> rewards{std::string(gameplay_api::gameplay_rewards_set)};
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("corpse_loot.restore", &restore_corpses, {}, {}, rewards));
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("corpse_loot.make", &make_corpses, {"corpse_loot.restore"}, {}, rewards));
    app.add_system(
        engine_api::Schedule::FixedUpdate,
        engine_api::system_desc("corpse_loot.end_in_reset", &end_in_reset_dungeons, {"corpse_loot.make"}, {}, rewards));
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("corpse_loot.age", &age_corpses, {"corpse_loot.end_in_reset"}, {}, rewards));
}

}  // namespace retreat::modules_corpse_loot
