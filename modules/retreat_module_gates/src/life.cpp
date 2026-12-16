// A gate's life where the game is decided: appearing, counting down, being cleared and closing.
#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/net_interest.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/time.hpp"

namespace retreat::modules_gates {

namespace {

namespace api = engine_api;
using gameplay_api::AreaId;
using gameplay_api::GateRank;

[[nodiscard]] std::uint32_t at_least_one_tick(api::World& world, float seconds) {
    return std::max<std::uint32_t>(
        gameplay_api::ticks_from_seconds(seconds, world.resource<api::FixedTime>().timestep_ns()), 1);
}

// "Boss defeated", shown to everyone in the dungeon (short: it must fit the HUD's text box).
void announce_clear(api::World& world, const GatesConfig& config, Vec3 feet) {
    const std::uint32_t lifetime = at_least_one_tick(world, config.announcement_seconds);
    const float whole_minutes = std::max(std::ceil(config.close_after_clear_seconds / 60.0F), 1.0F);
    // Clamped so the float-to-int conversion is defined whatever the game's number.
    const auto minutes = static_cast<std::uint32_t>(std::min(whole_minutes, 1.0e9F));
    const std::uint64_t number = ++world.resource<GateClock>().announced;
    const std::string name = "gate_clear_" + std::to_string(number);
    const auto made = world.spawn_named(name);
    if (!made) {
        std::cerr << "error: gates: cannot spawn `" << name << "`: " << made.error().message << '\n';
        return;
    }
    world.add<api::NetPose>(*made, api::NetPose{.translation = feet});
    world.add<api::Transform>(*made, api::Transform{.translation = feet});
    world.add<api::NetZoneWide>(*made);
    world.add<gameplay_api::Announcement>(*made, gameplay_api::Announcement::create(clear_text(minutes), lifetime));
    world.add<GateAnnouncement>(*made, GateAnnouncement{.ticks_left = lifetime});
}

}  // namespace

std::string gate_entity_name(std::uint64_t number) {
    return "gate_" + std::to_string(number);
}

std::string clear_text(std::uint32_t minutes) {
    return "Boss down: gate closes in " + std::to_string(minutes) + " min";
}

GateRank shown_rank(GateRank true_rank, bool misjudged) {
    if (misjudged) {
        return gameplay_api::weaker_gate_rank(true_rank).value_or(true_rank);
    }
    return true_rank;
}

std::set<AreaId> closed_slots(std::span<const GateSlot> slots, std::span<const AreaId> open) {
    std::set<AreaId> closed;
    for (const GateSlot& slot : slots) {
        if (std::ranges::find(open, slot.dungeon) == open.end()) {
            closed.insert(slot.dungeon);
        }
    }
    return closed;
}

std::vector<OpenGate> open_gates(api::World& world) {
    std::vector<std::pair<std::string, OpenGate>> found;
    for (const api::Entity entity : world.holders_of<GateLife>()) {
        if (world.has<api::RetiredEntity>(entity) || world.has<api::RemoveNetEntity>(entity)) {
            continue;
        }
        found.emplace_back(std::string(world.name_of(entity).value_or("")),
                           OpenGate{.entity = entity, .life = world.get<GateLife>(entity)});
    }
    std::ranges::stable_sort(found, {}, [](const auto& entry) -> const std::string& { return entry.first; });
    std::vector<OpenGate> gates;
    gates.reserve(found.size());
    for (auto& [name, gate] : found) {
        gates.push_back(std::move(gate));
    }
    return gates;
}

std::expected<void, std::string> open_gate(api::World& world, const GateSlot& slot, const GateSpot& spot,
                                           GateRank shown) {
    if (world.resource<gameplay_api::MapAreas>().get(slot.dungeon.value) == nullptr) {
        return std::unexpected("gate slot `" + slot.dungeon.value +
                               "` is not an area of the loaded map; add the area or remove the slot");
    }
    const auto open = open_gates(world);
    if (std::ranges::any_of(open, [&](const OpenGate& gate) { return gate.life.dungeon == slot.dungeon; })) {
        return std::unexpected("a gate into `" + slot.dungeon.value + "` is already open");
    }
    if (std::ranges::any_of(open, [&](const OpenGate& gate) { return gate.life.spot == spot.name; })) {
        return std::unexpected("a gate already stands at spot `" + spot.name + "`");
    }
    const float reach = world.resource<GatesConfig>().reach;
    const std::uint32_t lifetime = at_least_one_tick(world, world.resource<GatesConfig>().lifetime_seconds);
    const std::uint64_t number = ++world.resource<GateClock>().opened;
    const auto made = world.spawn_named(gate_entity_name(number));
    if (!made) {
        return std::unexpected("cannot spawn `" + gate_entity_name(number) + "`: " + made.error().message);
    }
    world.add<api::NetPose>(*made, api::NetPose{.translation = spot.feet});
    world.add<api::Transform>(*made, api::Transform{.translation = spot.feet});
    world.add<gameplay_api::EntryGate>(
        *made, gameplay_api::EntryGate{.dungeon = slot.dungeon, .shown_rank = shown, .reach = reach, .cleared = false});
    world.add<GateLife>(
        *made, GateLife{.dungeon = slot.dungeon, .spot = spot.name, .true_rank = slot.rank, .ticks_left = lifetime});
    return {};
}

void close_gate(api::World& world, api::Entity gate, const AreaId& dungeon) {
    std::vector<api::Entity> inside;
    world.for_each_named_in_name_order<const gameplay_api::PlayerId, const gameplay_api::InArea>(
        [&](api::Entity entity, const gameplay_api::PlayerId&, const gameplay_api::InArea& area) {
            if (!world.has<api::RetiredEntity>(entity) && area.area == dungeon) {
                inside.push_back(entity);
            }
        });
    for (const api::Entity body : inside) {
        if (const auto place = gameplay_api::city_arrival(world, body)) {
            gameplay_api::send_character_to(world, body, *place);
        } else {
            std::cerr << "error: gates: the map has no home area spawn point to send characters to\n";
        }
    }
    world.add<api::RemoveNetEntity>(gate);
    gameplay_api::write_message(world, gameplay_api::DungeonReset{.area = dungeon});
}

void spawn_one(api::World& world) {
    const GatesConfig config = world.resource<GatesConfig>();
    const auto open = open_gates(world);
    const gameplay_api::MapAreas areas = world.resource<gameplay_api::MapAreas>();
    std::vector<const GateSlot*> free_slots;
    for (const GateSlot& slot : config.slots) {
        if (areas.get(slot.dungeon.value) != nullptr &&
            std::ranges::none_of(open, [&](const OpenGate& gate) { return gate.life.dungeon == slot.dungeon; })) {
            free_slots.push_back(&slot);
        }
    }
    std::vector<const GateSpot*> free_spots;
    for (const GateSpot& spot : config.spots) {
        if (std::ranges::none_of(open, [&](const OpenGate& gate) { return gate.life.spot == spot.name; })) {
            free_spots.push_back(&spot);
        }
    }
    if (free_slots.empty() || free_spots.empty()) {
        return;
    }
    auto& rng = world.resource<api::SimulationRng>().rng;
    const GateSlot slot = *free_slots[static_cast<std::size_t>(rng.next_u64() % free_slots.size())];
    const GateSpot spot = *free_spots[static_cast<std::size_t>(rng.next_u64() % free_spots.size())];
    const bool misjudged = config.misjudge_one_in > 0 && rng.next_u64() % config.misjudge_one_in == 0;
    if (const auto opened = open_gate(world, slot, spot, shown_rank(slot.rank, misjudged)); !opened) {
        std::cerr << "error: gates: " << opened.error() << '\n';
    }
}

// Every tick (in gameplay.act): the first gate, the spawn clock, and gates counting down and closing.
void run_gates(api::World& world) {
    if (!gameplay_api::is_authority(world) || world.resource<gameplay_api::MapAreas>().areas.empty()) {
        return;
    }
    const GatesConfig config = world.resource<GatesConfig>();
    if (!world.resource<GateClock>().started) {
        world.resource<GateClock>().started = true;
        if (config.first_gate) {
            // Checked by problems() at install.
            const GateSlot* slot = config.slot(config.first_gate->dungeon);
            const GateSpot* spot = config.spot(config.first_gate->spot);
            if (slot != nullptr && spot != nullptr) {
                if (const auto opened = open_gate(world, *slot, *spot, slot->rank); !opened) {
                    std::cerr << "error: gates: the first gate did not open: " << opened.error() << '\n';
                }
            }
        }
    }
    for (auto& gate : open_gates(world)) {
        if (gate.life.ticks_left <= 1) {
            close_gate(world, gate.entity, gate.life.dungeon);
        } else {
            --gate.life.ticks_left;
            world.add<GateLife>(gate.entity, gate.life);
        }
    }
    const std::uint64_t every = at_least_one_tick(world, config.spawn_every_seconds);
    auto& clock = world.resource<GateClock>();
    ++clock.ticks;
    if (clock.ticks >= every) {
        clock.ticks = 0;
        spawn_one(world);
    }
}

// A boss died (in gameplay.drops): the gate into its dungeon is cleared, closes soon, and everyone in the dungeon is
// told.
void clear_on_boss(api::World& world) {
    const auto defeats = gameplay_api::read_messages<gameplay_api::BossDefeated>(world);
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    const GatesConfig config = world.resource<GatesConfig>();
    const std::uint32_t after_clear = at_least_one_tick(world, config.close_after_clear_seconds);
    for (const auto& defeat : defeats) {
        for (auto& open : open_gates(world)) {
            const auto* found = world.try_get<const gameplay_api::EntryGate>(open.entity);
            if (found == nullptr || open.life.dungeon != defeat.area || found->cleared) {
                continue;
            }
            gameplay_api::EntryGate gate = *found;
            gate.cleared = true;
            open.life.ticks_left = std::min(open.life.ticks_left, after_clear);
            world.add<gameplay_api::EntryGate>(open.entity, gate);
            world.add<GateLife>(open.entity, open.life);
            announce_clear(world, config, defeat.feet);
        }
    }
}

// "Boss defeated" announcements count down and go (where the game is decided).
void age_announcements(api::World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    std::vector<api::Entity> found;
    for (const api::Entity entity : world.holders_of<GateAnnouncement>()) {
        if (!world.has<api::RetiredEntity>(entity) && !world.has<api::RemoveNetEntity>(entity) &&
            world.has<gameplay_api::Announcement>(entity)) {
            found.push_back(entity);
        }
    }
    for (const api::Entity entity : found) {
        const GateAnnouncement age = world.get<GateAnnouncement>(entity);
        if (age.ticks_left <= 1) {
            world.add<api::RemoveNetEntity>(entity);
            continue;
        }
        auto announcement = world.get<gameplay_api::Announcement>(entity);
        announcement.ticks_left = age.ticks_left - 1;
        world.add<GateAnnouncement>(entity, GateAnnouncement{.ticks_left = age.ticks_left - 1});
        world.add<gameplay_api::Announcement>(entity, announcement);
    }
}

// The slots with no open gate, for the other modules (the contract's ClosedDungeons; in gameplay.drops, after every
// gate opened or closed this tick).
void publish_closed_dungeons(api::World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    std::vector<AreaId> open;
    for (const auto& gate : open_gates(world)) {
        open.push_back(gate.life.dungeon);
    }
    auto closed = closed_slots(world.resource<GatesConfig>().slots, open);
    auto& published = world.resource<gameplay_api::ClosedDungeons>();
    if (published.areas != closed) {
        published.areas = std::move(closed);
    }
}

}  // namespace retreat::modules_gates
