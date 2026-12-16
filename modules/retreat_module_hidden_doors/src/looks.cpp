// How a door looks (render only, every frame from shared state): while open the piece's own drawing is hidden and the
// look entity `hidden_door_<piece>/look` rolls aside; while closed the look is hidden and the piece draws as the map
// made it.
#include <string>

#include "internal.hpp"
#include "retreat_engine_api/character_visual.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/visuals.hpp"

namespace retreat::modules_hidden_doors {

namespace {

namespace api = engine_api;

// The dirt brown of the default look.
constexpr Vec3 dirt_brown{0.42F, 0.3F, 0.18F};

api::Entity spawn_look(api::World& world, const std::string& piece, Vec3 half_extents) {
    const auto model = world.resource<HiddenDoorsConfig>().model;
    const auto made = world.spawn_named(door_look_name(piece));
    if (!made) {
        throw api::FatalError("hidden_doors: cannot spawn `" + door_look_name(piece) + "`: " + made.error().message);
    }
    world.add<api::Transform>(*made);
    world.add<api::HideVisuals>(*made);
    if (model) {
        world.add<api::CharacterVisual>(*made, api::CharacterVisual{.model = *model});
    } else {
        world.add<api::BoxVisual>(*made,
                                  api::BoxVisual{.size = half_extents * 2.0F, .color = dirt_brown, .glow = 0.0F});
    }
    return *made;
}

[[nodiscard]] bool same_transform(const api::Transform& a, const api::Transform& b) {
    return a.translation == b.translation && a.rotation == b.rotation && a.scale == b.scale;
}

}  // namespace

// Every frame: the piece and the look follow each door's shared state.
void dress_doors(api::World& world) {
    const HiddenDoorsConfig config = world.resource<HiddenDoorsConfig>();
    if (config.doors.empty()) {
        return;
    }
    auto& drawn = world.resource<DrawnDoors>();
    const auto states = doors_here(world);
    for (const HiddenDoor& door : config.doors) {
        const auto piece = piece_entity(world, door.piece);
        const auto box = piece ? piece_box(world, *piece) : std::nullopt;
        if (!box) {
            continue;
        }
        const auto& [transform, half] = *box;
        const auto known = drawn.looks.find(door.piece);
        const api::Entity look = known != drawn.looks.end() && world.is_alive(known->second)
                                     ? known->second
                                     : spawn_look(world, door.piece, half);
        drawn.looks[door.piece] = look;
        const auto state = states.find(door.piece);
        const bool open = state != states.end() && state->second.second.open;
        if (open) {
            const float fraction = roll_fraction(world, state->second.second);
            const RollPose pose = roll_pose(fraction, door.roll_direction, door.roll_distance, half.y);
            const api::Transform placed{.translation = transform.translation + pose.offset,
                                        .rotation = pose.rotation() * transform.rotation,
                                        .scale = {1.0F, 1.0F, 1.0F}};
            const auto* current = world.try_get<const api::Transform>(look);
            if (current == nullptr || !same_transform(*current, placed)) {
                world.add<api::Transform>(look, placed);
            }
            if (world.has<api::HideVisuals>(look)) {
                world.remove<api::HideVisuals>(look);
            }
            if (!world.has<api::HideVisuals>(*piece)) {
                world.add<api::HideVisuals>(*piece);
                drawn.hidden[door.piece] = *piece;
            }
        } else {
            if (!world.has<api::HideVisuals>(look)) {
                world.add<api::HideVisuals>(look);
            }
            const auto hidden = drawn.hidden.find(door.piece);
            if (hidden != drawn.hidden.end()) {
                if (hidden->second == *piece) {
                    world.remove<api::HideVisuals>(*piece);
                }
                drawn.hidden.erase(hidden);
            }
        }
    }
}

}  // namespace retreat::modules_hidden_doors
