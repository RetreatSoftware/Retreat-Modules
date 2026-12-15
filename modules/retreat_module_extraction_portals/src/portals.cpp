// Opening, ageing and closing portals, and the commands that open them by hand.
#include <algorithm>
#include <cstdint>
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
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/gate.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/time.hpp"

namespace retreat::modules_extraction_portals {

namespace {

namespace api = engine_api;
using gameplay_api::ExtractionSpot;

// The areas of `spots` (in map order) and the spots of each.
std::vector<std::pair<gameplay_api::AreaId, std::vector<ExtractionSpot>>> spots_by_area(
    const gameplay_api::MapAreas& areas, const std::vector<ExtractionSpot>& spots) {
    std::vector<std::pair<gameplay_api::AreaId, std::vector<ExtractionSpot>>> grouped;
    for (const auto& spot : spots) {
        const auto* area = areas.at(spot.feet);
        if (area == nullptr) {
            continue;
        }
        const auto found = std::ranges::find_if(grouped, [&](const auto& entry) { return entry.first == area->id; });
        if (found == grouped.end()) {
            grouped.emplace_back(area->id, std::vector<ExtractionSpot>{spot});
        } else {
            found->second.push_back(spot);
        }
    }
    return grouped;
}

// Opens a portal at `spot` for `seconds`, announced with `text` when given (authoritative machine). Every portal is
// zone-wide when announcing is on, so everyone in the dungeon sees it.
void open_portal_for(api::World& world, const ExtractionSpot& spot, float seconds, const std::string* text) {
    const auto config = world.resource<const ExtractionPortalsConfig>();
    const auto lifetime = std::max<std::uint32_t>(
        gameplay_api::ticks_from_seconds(seconds, world.resource<const api::FixedTime>().timestep_ns()), 1);
    // The counter moves even when the spawn fails (as in Rust), so a name that is taken is skipped, not retried
    // forever.
    const auto number = ++world.resource<PortalClock>().opened;
    const auto made = world.spawn_named("extraction_" + std::to_string(number));
    if (!made) {
        report_spawn_failure("extraction_" + std::to_string(number), made.error());
        return;
    }
    const api::Entity portal = *made;
    world.add<api::NetPose>(portal, api::NetPose{.translation = spot.feet});
    world.add<api::Transform>(portal, api::Transform{.translation = spot.feet});
    world.add<ExtractionPortal>(portal,
                                ExtractionPortal{.spot = spot.name, .ticks_left = lifetime, .reach = config.reach});
    world.add<gameplay_api::MapMarker>(portal,
                                       gameplay_api::MapMarker{.kind = gameplay_api::MarkerKind::ExtractionPortal});
    if (config.announced) {
        world.add<api::NetZoneWide>(portal);
        if (text != nullptr) {
            world.add<gameplay_api::Announcement>(portal, gameplay_api::Announcement::create(*text, lifetime));
        }
    }
}

// Opens a portal at `spot` (authoritative machine) for the configured lifetime.
void open_portal(api::World& world, const ExtractionSpot& spot) {
    const std::string text = "An extraction portal opened";
    open_portal_for(world, spot, world.resource<const ExtractionPortalsConfig>().lifetime_seconds, &text);
}

[[nodiscard]] bool is_open_at(api::World& world, const std::string& spot) {
    const auto open = open_portals(world);
    return std::ranges::any_of(open, [&](const OpenPortal& portal) { return portal.portal.spot == spot; });
}

// `extraction.open_now <spot>` for the spot `name`.
api::CommandResult open_now_named(api::World& world, const api::CommandArgs& args, const std::string& name) {
    if (!gameplay_api::is_authority(world)) {
        return std::unexpected(args.failure("only the machine that decides the game opens portals"));
    }
    const auto spots = world.resource<const gameplay_api::ExtractionSpots>().spots;
    const auto found = std::ranges::find_if(spots, [&](const ExtractionSpot& spot) { return spot.name == name; });
    if (found == spots.end()) {
        std::string known;
        for (const auto& spot : spots) {
            known += (known.empty() ? "" : ", ") + spot.name;
        }
        return std::unexpected(args.failure("no extraction spot `" + name + "`; spots: " +
                                            (known.empty() ? std::string("none (the map has none)") : known)));
    }
    if (is_open_at(world, name)) {
        return std::unexpected(args.failure("a portal is already open at `" + name + "`"));
    }
    open_portal(world, *found);
    return api::CommandOutcome::proceed();
}

}  // namespace

std::vector<OpenPortal> open_portals(api::World& world) {
    std::vector<OpenPortal> found;
    world.for_each_named_in_name_order<const ExtractionPortal, const api::NetPose>(
        [&](api::Entity entity, const ExtractionPortal& portal, const api::NetPose& pose) {
            if (world.has<api::RetiredEntity>(entity) || world.has<api::RemoveNetEntity>(entity)) {
                return;
            }
            found.push_back({.entity = entity, .portal = portal, .at = pose.translation});
        });
    return found;
}

// Portals count down and close.
void age_portals(api::World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    for (auto& open : open_portals(world)) {
        if (open.portal.ticks_left <= 1) {
            world.add<api::RemoveNetEntity>(open.entity);
            continue;
        }
        --open.portal.ticks_left;
        if (auto* announcement = world.try_get<gameplay_api::Announcement>(open.entity)) {
            announcement->ticks_left = open.portal.ticks_left;
        }
        world.add<ExtractionPortal>(open.entity, open.portal);
    }
}

// Every check, each dungeon may open a portal by chance (see the module docs).
void open_by_chance(api::World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    const auto config = world.resource<const ExtractionPortalsConfig>();
    const auto every = std::max<std::uint64_t>(
        gameplay_api::ticks_from_seconds(config.check_seconds, world.resource<const api::FixedTime>().timestep_ns()),
        1);
    auto& clock = world.resource<PortalClock>();
    ++clock.ticks;
    if (clock.ticks % every != 0) {
        return;
    }
    const auto grouped = spots_by_area(world.resource<const gameplay_api::MapAreas>(),
                                       world.resource<const gameplay_api::ExtractionSpots>().spots);
    const auto open = open_portals(world);
    for (const auto& [area, spots] : grouped) {
        std::vector<std::string> used;
        for (const auto& portal : open) {
            if (std::ranges::any_of(spots,
                                    [&](const ExtractionSpot& spot) { return spot.name == portal.portal.spot; })) {
                used.push_back(portal.portal.spot);
            }
        }
        if (used.size() >= config.max_open_per_area) {
            continue;
        }
        std::vector<const ExtractionSpot*> free;
        for (const auto& spot : spots) {
            if (std::ranges::find(used, spot.name) == used.end()) {
                free.push_back(&spot);
            }
        }
        // Both draws happen whenever the area has room, as in Rust (the golden test replays the dice).
        auto& rng = world.resource<api::SimulationRng>().rng;
        const std::uint64_t roll = rng.next_u64() % 100;
        if (roll >= config.open_chance_percent || free.empty()) {
            continue;
        }
        const std::uint64_t pick = rng.next_u64() % free.size();
        open_portal(world, *free[static_cast<std::size_t>(pick)]);
    }
}

// A boss died: a portal opens where it fell (authoritative machine). It has no announcement of its own (decided
// 2026-12-02): the clear is announced by whoever owns it (`gates`: "Boss down: gate closes in 10 min"), and two
// announcements at once showed only the newest, hiding the gate's.
void open_at_bosses(api::World& world) {
    const auto defeats = gameplay_api::read_messages<gameplay_api::BossDefeated>(world);
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    const float seconds = world.resource<const ExtractionPortalsConfig>().boss_portal_seconds;
    for (const auto& defeat : defeats) {
        const ExtractionSpot spot{.name = "boss_" + defeat.area.value, .feet = defeat.feet};
        if (is_open_at(world, spot.name)) {
            continue;
        }
        open_portal_for(world, spot, seconds, nullptr);
    }
}

// A dungeon was reset (its gate closed): its open portals close (authoritative machine).
void close_in_reset_dungeons(api::World& world) {
    const auto resets = gameplay_api::read_messages<gameplay_api::DungeonReset>(world);
    if (!gameplay_api::is_authority(world) || resets.empty()) {
        return;
    }
    const auto areas = world.resource<const gameplay_api::MapAreas>();
    for (const auto& open : open_portals(world)) {
        const auto* area = areas.at(open.at);
        if (area != nullptr && std::ranges::any_of(resets, [&](const auto& reset) { return reset.area == area->id; })) {
            world.add<api::RemoveNetEntity>(open.entity);
        }
    }
}

// `extraction.open_now <spot>`: opens a portal at that spot now (where the game is decided).
api::CommandResult open_now_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto name = args.parse<std::string>(0, "spot");
    if (!name) {
        return std::unexpected(name.error());
    }
    return open_now_named(world, args, *name);
}

// `extraction.open_only <spot>`: after this tick the one open portal is at that spot (module docs); every other one
// closes now.
api::CommandResult open_only_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto name = args.parse<std::string>(0, "spot");
    if (!name) {
        return std::unexpected(name.error());
    }
    bool kept = false;
    if (gameplay_api::is_authority(world)) {
        const auto& spots = world.resource<const gameplay_api::ExtractionSpots>().spots;
        if (std::ranges::any_of(spots, [&](const ExtractionSpot& spot) { return spot.name == *name; })) {
            for (const auto& open : open_portals(world)) {
                if (open.portal.spot == *name) {
                    kept = true;
                } else {
                    world.add<api::RemoveNetEntity>(open.entity);
                }
            }
        }
    }
    if (kept) {
        return api::CommandOutcome::proceed();
    }
    return open_now_named(world, args, *name);
}

// `assert.extraction_portals <count>`.
api::CommandResult assert_portals_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::uint32_t>(0, "count");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto found = open_portals(world).size();
    if (found != *expected) {
        return std::unexpected(args.failure(std::to_string(found) + " extraction portals are seen, expected " +
                                            std::to_string(*expected)));
    }
    return api::CommandOutcome::proceed();
}

}  // namespace retreat::modules_extraction_portals
