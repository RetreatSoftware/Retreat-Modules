// The module's systems, command handlers and local state, shared by its source files.
#pragma once

#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/entity.hpp"
#include "retreat_engine_api/name.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/interaction.hpp"
#include "retreat_gameplay_api/spawn.hpp"

namespace retreat::modules_entry_portals {

// A spawn that fails names the entity and says why; the contract has no logger, so it goes to stderr like the other
// module diagnostics. Silently skipping it would leave the object missing with no trace.
inline void report_spawn_failure(const std::string& name, const engine_api::NameError& error) {
    std::cerr << "error: entry_portals: cannot spawn `" << name << "`: " << error.message << '\n';
}

// ---- module-local state (never sent; the World owns it, so snapshots see it) ----

// On a permanent entrance entity (`entrance_<name>`), where the game is decided.
struct EntranceOf {
    std::string name;
};

// On an arrival announcement (`arrival_<n>`), where the game is decided: ticks it has left.
struct ArrivalAnnouncement {
    std::uint32_t ticks_left = 0;
};

// Numbers the arrival announcements of this machine (a resource).
struct ArrivalCount {
    std::uint64_t count = 0;
};

// The hits and attacks of this tick, read once for every channel (a resource).
struct ChannelEvents {
    // Bodies that lost hit points this tick.
    std::vector<engine_api::Entity> hurt{};
    // Bodies that started an attack or an ability this tick.
    std::vector<engine_api::Entity> attackers{};
};

// On a body: the highest trip count this machine has heard (the first sight is silent).
struct TripsHeard {
    std::uint32_t trips = 0;
};

// The look of a city portal (render only; one per spot of the loaded map).
struct CityPortalLook {};

// A resource: the spots the city portal looks were made for.
struct CityPortalSpotsDrawn {
    std::vector<gameplay_api::EntryPortalSpot> spots{};
    bool drawn = false;
};

// An entrance marker that has its look.
struct EntranceDressed {};

// ---- module.cpp ----
void protect_until_attack(engine_api::World& world);
void count_down_way_out(engine_api::World& world);

// ---- entrance.cpp ----
void keep_entrances(engine_api::World& world);
void age_announcements(engine_api::World& world);
void announce_arrival(engine_api::World& world, const gameplay_api::DungeonEntrance& entrance);
// The entrance whose reach holds `body`'s feet.
[[nodiscard]] std::optional<gameplay_api::DungeonEntrance> entrance_at(engine_api::World& world,
                                                                       engine_api::Entity body);

// ---- portal_place.cpp ----
// Every place to enter from that this machine knows: the static spots, then the open gates (named after their entity,
// at their NetPose).
[[nodiscard]] std::vector<gameplay_api::EntryPortalSpot> entry_places(engine_api::World& world);
// The place to enter from whose reach holds `feet` (the nearest when several do).
[[nodiscard]] std::optional<gameplay_api::EntryPortalSpot> entry_place_near(engine_api::World& world,
                                                                            gameplay_api::Vec3 feet);

// ---- channel.cpp ----
void read_events(engine_api::World& world);
void run_channels(engine_api::World& world);
// Ticks a channel of `action` takes (0: no channel, the trip happens at the press).
[[nodiscard]] std::uint32_t channel_ticks(engine_api::World& world, gameplay_api::ChannelAction action);
// The channel of `body` if it is one of this module's.
[[nodiscard]] std::optional<gameplay_api::Channel> current_channel(engine_api::World& world, engine_api::Entity body);
// Starts the channel of `action` for `body` standing at `feet`.
void begin_channel(engine_api::World& world, engine_api::Entity body, gameplay_api::ChannelAction action,
                   std::uint32_t ticks, gameplay_api::Vec3 feet);
// Ends the channel of `body` with no effect and tells why.
void cancel_channel(engine_api::World& world, engine_api::Entity body, std::string_view text);

// ---- commands.cpp ----
// A channel of this module completed: checks again what can change meanwhile and makes the trip.
void complete_channel(engine_api::World& world, engine_api::Entity body, gameplay_api::ChannelAction action);
engine_api::CommandResult enter_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult leave_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult interact_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_protected(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_unprotected(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_entrance_portals(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_notice(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_way_out(engine_api::World& world, const engine_api::CommandArgs& args);

// ---- sounds.cpp ----
void attach_trips(engine_api::World& world);
void play_trip_sounds(engine_api::World& world);
// Counts a trip of `body` arriving at `feet` (in the command that sends it).
void count_trip(engine_api::World& world, engine_api::Entity body, gameplay_api::Vec3 feet);

// ---- looks.cpp (render only) ----
void place_city_portals(engine_api::World& world);
void dress_entrance_portals(engine_api::World& world);
void show_panel(engine_api::World& world);

}  // namespace retreat::modules_entry_portals
