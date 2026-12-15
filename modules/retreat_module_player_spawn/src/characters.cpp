// Saved characters (crawler plan, phase 1; used when PlayerSpawnConfig::spawn_on_join is off): a body appears when its
// player starts playing a character (CharacterEntered), at the place the character was saved, and its place is saved
// when it stops (CharacterLeft), when its player disconnects (NetClientLeft, the body leaves at once in the safe city;
// elsewhere it lingers, linger.cpp) and every `autosave_seconds`. A takeover (NetClientRejoined in the same tick as the
// leave) hands the body to the new connection instead.
//
// The place is this module's record part `player_spawn` of `character/<id>`. Saving needs the server's records, so it
// happens only where the game is decided.
#include "retreat_module_player_spawn/characters.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

#include "internal.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/spawn_choice.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_player_spawn/config.hpp"
#include "retreat_module_player_spawn/spawn.hpp"

namespace retreat::modules_player_spawn {
namespace {

namespace api = engine_api;
namespace store = engine_store;
using gameplay_api::PlayerId;
using gameplay_api::PlayingCharacter;
using gameplay_api::SpawnPoint;
using gameplay_api::Vec3;

// The data version of the saved place.
constexpr std::uint32_t place_record_version = 1;

[[nodiscard]] store::RecordKey place_key(const PlayingCharacter& character) {
    return {.owner = gameplay_api::character_record_owner(character.id), .part = std::string(place_record_part)};
}

[[nodiscard]] std::optional<float> number(const store::Json& value) {
    if (!value.is_number()) {
        return std::nullopt;
    }
    return static_cast<float>(value.get<double>());
}

// The saved place of a character, if there is one and it can be read.
[[nodiscard]] std::optional<SpawnPoint> saved_place(const store::RecordStore& records,
                                                    const PlayingCharacter& character) {
    const store::RecordKey key = place_key(character);
    const auto read = records.read(key);
    if (!read) {
        warn(std::format("player_spawn: {}; the character starts at a spawn point", read.error().message));
        return std::nullopt;
    }
    if (!read->has_value()) {
        return std::nullopt;
    }
    const store::StoredRecord& record = **read;
    if (const auto current = record.check_not_newer_than(key, place_record_version); !current) {
        warn(std::format("player_spawn: {}", current.error().message));
        return std::nullopt;
    }
    if (!record.data.is_object() || !record.data.contains("feet") || !record.data.contains("yaw")) {
        return std::nullopt;
    }
    const store::Json& feet = record.data["feet"];
    if (!feet.is_array() || feet.size() < 3) {
        return std::nullopt;
    }
    const auto x = number(feet[0]);
    const auto y = number(feet[1]);
    const auto z = number(feet[2]);
    const auto yaw = number(record.data["yaw"]);
    if (!x || !y || !z || !yaw) {
        return std::nullopt;
    }
    return SpawnPoint{.feet = {*x, *y, *z}, .yaw = *yaw};
}

[[nodiscard]] bool is_leaving(api::World& world, api::Entity entity) {
    return world.has<api::RetiredEntity>(entity) || world.has<api::RemovePhysicsBody>(entity);
}

// The live body of `player`.
[[nodiscard]] std::optional<api::Entity> body_of(api::World& world, PlayerId player) {
    std::optional<api::Entity> found;
    world.for_each_named_in_name_order<const PlayerId>([&](api::Entity entity, const PlayerId& id) {
        if (!found && id == player && !is_leaving(world, entity)) {
            found = entity;
        }
    });
    return found;
}

}  // namespace

std::optional<SpawnPoint> entry_place(std::optional<SpawnPoint> saved, const gameplay_api::MapAreas& areas,
                                      std::span<const SpawnPoint> points, std::span<const Vec3> occupied) {
    const auto still_valid = [&areas](const SpawnPoint& place) {
        return std::isfinite(place.feet.x) && std::isfinite(place.feet.y) && std::isfinite(place.feet.z) &&
               std::isfinite(place.yaw) && (areas.areas.empty() || areas.at(place.feet) != nullptr);
    };
    if (saved && still_valid(*saved)) {
        return saved;
    }
    const gameplay_api::Area* home = areas.home();
    const std::vector<SpawnPoint> home_points = home != nullptr ? gameplay_api::MapAreas::spawn_points_in(points, *home)
                                                                : std::vector<SpawnPoint>(points.begin(), points.end());
    const auto index = gameplay_api::choose_spawn_point(home_points, occupied);
    if (!index) {
        return std::nullopt;
    }
    return home_points[*index];
}

std::string character_body_name(const PlayingCharacter& character, std::uint64_t entry) {
    return std::format("character_{}_{}", character.id.value, entry);
}

void save_place(api::World& world, api::Entity entity) {
    const auto size = world.resource<const gameplay_api::CharacterSize>();
    Vec3 center{};
    if (const auto* teleport = world.try_get<const api::PhysicsTeleport>(entity)) {
        center = teleport->position;
    } else if (const auto* transform = world.try_get<const api::Transform>(entity)) {
        center = transform->translation;
    } else {
        return;
    }
    const auto* look = world.try_get<const gameplay_api::LookAngles>(entity);
    save_place_at(world, entity, SpawnPoint{.feet = size.feet(center), .yaw = look != nullptr ? look->yaw : 0.0F});
}

void save_place_at(api::World& world, api::Entity entity, SpawnPoint place) {
    const auto* character = world.try_get<const PlayingCharacter>(entity);
    auto* records = world.try_resource<store::RecordStore>();
    if (character == nullptr || records == nullptr) {
        return;
    }
    store::Json data = store::Json::object();
    data["feet"] = store::Json::array(
        {static_cast<double>(place.feet.x), static_cast<double>(place.feet.y), static_cast<double>(place.feet.z)});
    data["yaw"] = static_cast<double>(place.yaw);
    if (const auto put = records->put(place_key(*character), place_record_version, std::move(data)); !put) {
        warn(std::format("player_spawn: the place of {} was not saved: {}", character->id.value, put.error().message));
    }
}

void spawn_entered_characters(api::World& world) {
    for (const auto& message : gameplay_api::read_messages<gameplay_api::CharacterEntered>(world)) {
        // Logging in during the linger takes the body back (crawler phase 4).
        if (const auto body = lingering_body(world, message.character.id)) {
            take_back(world, *body, message.player);
            continue;
        }
        const auto* records = world.try_resource<store::RecordStore>();
        const std::optional<SpawnPoint> saved =
            records != nullptr ? saved_place(*records, message.character) : std::nullopt;
        const std::vector<Vec3> occupied = occupied_feet(world);
        const auto place = entry_place(saved, world.resource<const gameplay_api::MapAreas>(),
                                       world.resource<const gameplay_api::SpawnPoints>().points, occupied);
        if (!place) {
            warn(std::format("player_spawn: {} cannot enter: no saved place and no spawn point; load a map first",
                             message.character.name));
            continue;
        }
        const std::uint64_t entry = ++world.resource<CharacterEntries>().count;
        const auto body =
            spawn_character_named(world, message.player, *place, character_body_name(message.character, entry));
        if (body) {
            world.add<PlayingCharacter>(*body, message.character);
        } else {
            warn(std::format("player_spawn: {} cannot enter: {}", message.character.name, body.error().message));
        }
    }
}

void remove_left_characters(api::World& world) {
    for (const auto& message : gameplay_api::read_messages<gameplay_api::CharacterLeft>(world)) {
        const auto body = body_of(world, message.player);
        if (!body) {
            continue;
        }
        const auto* playing = world.try_get<const PlayingCharacter>(*body);
        if (playing != nullptr && playing->id == message.character) {
            leave_or_linger(world, *body);
        }
    }
}

void handle_disconnected_characters(api::World& world) {
    const auto& left = world.resource<api::TickMessages<api::NetClientLeft>>().read();
    const auto& rejoined = world.resource<api::TickMessages<api::NetClientRejoined>>().read();
    for (const auto& message : left) {
        const auto body = body_of(world, PlayerId{.value = message.client_id});
        if (!body || !world.has<PlayingCharacter>(*body)) {
            continue;
        }
        const auto takeover =
            std::ranges::find(rejoined, message.client_id, &api::NetClientRejoined::previous_client_id);
        if (takeover != rejoined.end()) {
            // The same character, played from the new connection, where it stands.
            world.add<PlayerId>(*body, PlayerId{.value = takeover->client_id});
        } else {
            leave_or_linger(world, *body);
        }
    }
}

void autosave_places(api::World& world) {
    if (world.try_resource<store::RecordStore>() == nullptr) {
        return;
    }
    const api::DurationNs timestep = world.resource<const api::FixedTime>().timestep_ns();
    const float seconds = world.resource<const PlayerSpawnConfig>().autosave_seconds;
    const std::uint32_t every = std::max(gameplay_api::ticks_from_seconds(seconds, timestep), 1U);
    if (++world.resource<AutosaveTicks>().count % every != 0) {
        return;
    }
    std::vector<std::pair<std::string, api::Entity>> bodies;
    world.for_each_named_in_name_order<const PlayingCharacter>(
        [&](api::Entity entity, const PlayingCharacter& character) {
            if (!is_leaving(world, entity)) {
                bodies.emplace_back(character.id.value, entity);
            }
        });
    std::ranges::stable_sort(bodies, {}, &std::pair<std::string, api::Entity>::first);
    for (const auto& [id, body] : bodies) {
        save_place(world, body);
    }
}

}  // namespace retreat::modules_player_spawn
