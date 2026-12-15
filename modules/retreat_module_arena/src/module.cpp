#include "retreat_module_arena/module.hpp"

#include <array>
#include <expected>
#include <memory>
#include <stdexcept>

#include "floor.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_assets/assets.hpp"
#include "retreat_engine_assets/shapes.hpp"
#include "retreat_engine_gpu/image.hpp"
#include "retreat_gameplay_api/contract.hpp"

namespace retreat::modules_arena {

namespace {

using engine_api::CommandArgs;
using engine_api::CommandResult;
using engine_api::World;

// sRGB.
std::array<float, 3> graybox_color(PieceKind kind) {
    switch (kind) {
        case PieceKind::Floor:
            return {0.7F, 0.7F, 0.7F};
        case PieceKind::Wall:
        case PieceKind::Pillar:
            return {0.45F, 0.5F, 0.6F};
        case PieceKind::Platform:
            return {0.55F, 0.7F, 0.55F};
        case PieceKind::Stair:
            return {0.7F, 0.7F, 0.75F};
        case PieceKind::Cover:
            return {0.8F, 0.55F, 0.3F};
    }
    return {1.0F, 1.0F, 1.0F};
}

std::shared_ptr<const engine_assets::MaterialAsset> piece_material(PieceKind kind) {
    auto material = std::make_shared<engine_assets::MaterialAsset>();
    material->roughness = 0.9F;
    if (kind == PieceKind::Floor) {
        // A texture is multiplied by the base color, and the tiles carry their own colors.
        material->base_texture = floor_tiles();
    } else {
        const auto color = graybox_color(kind);
        material->base_color = {engine_gpu::srgb_to_linear(color[0]), engine_gpu::srgb_to_linear(color[1]),
                                engine_gpu::srgb_to_linear(color[2]), 1.0F};
    }
    return material;
}

void spawn_piece(World& world, const MapPiece& piece, engine_api::Entity entity) {
    const auto size = piece.size();
    world.add<ArenaPiece>(entity, ArenaPiece{.kind = piece.kind});
    engine_api::PhysicsBody body;
    body.kind = engine_api::PhysicsBodyKind::Fixed;
    body.shape = engine_api::PhysicsShape::cuboid(size * 0.5F);
    world.add<engine_api::PhysicsBody>(entity, body);
    engine_api::Transform transform;
    transform.translation = piece.center();
    world.add<engine_api::Transform>(entity, transform);
    engine_assets::MeshRenderer renderer;
    renderer.mesh = engine_assets::box_mesh(size.x, size.y, size.z);
    renderer.material = piece_material(piece.kind);
    world.add<engine_assets::MeshRenderer>(entity, renderer);
}

template <typename Resource, typename Spots>
void publish(World& world, Spots spots) {
    Resource resource;
    resource = Resource{std::move(spots)};
    world.insert_resource<Resource>(std::move(resource));
}

CommandResult load_command(World& world, const CommandArgs& args) {
    if (const auto expected = args.expect_count(1); !expected) {
        return std::unexpected(expected.error());
    }
    const auto name_argument = args.parse<std::string>(0, "map");
    if (!name_argument) {
        return std::unexpected(name_argument.error());
    }
    const std::string& id = *name_argument;
    const auto& maps = world.resource<ArenaMaps>();
    const MapBuilder build = maps.get(id);
    if (build == nullptr) {
        return std::unexpected(args.failure("unknown map `" + id + "`; known maps: " + maps.ids() +
                                            " (a game adds its own with `add_arena_map`)"));
    }
    if (const auto* loaded = world.try_resource<LoadedArena>()) {
        return std::unexpected(args.failure("map `" + loaded->id + "` is already loaded; one map per session"));
    }
    ArenaMap map = build();
    if (const auto problems = validate_map(map); !problems.empty()) {
        std::string joined;
        for (const std::string& problem : problems) {
            joined += joined.empty() ? "" : "; ";
            joined += problem;
        }
        return std::unexpected(args.failure("map `" + id + "` is invalid: " + joined));
    }
    for (const MapPiece& piece : map.pieces) {
        const std::string name = piece_entity_name(piece.name);
        if (world.find_by_name(name).has_value()) {
            return std::unexpected(args.failure("an entity named `" + name + "` already exists"));
        }
    }
    for (const MapPiece& piece : map.pieces) {
        const std::string name = piece_entity_name(piece.name);
        const auto entity = world.spawn_named(name);
        if (!entity) {
            return std::unexpected(args.failure("an entity named `" + name + "` already exists"));
        }
        spawn_piece(world, piece, *entity);
    }
    publish<gameplay_api::SpawnPoints>(world, std::move(map.spawn_points));
    publish<gameplay_api::PickupSpots>(world, std::move(map.pickup_spots));
    publish<gameplay_api::ServiceSpots>(world, std::move(map.service_spots));
    publish<gameplay_api::MapAreas>(world, std::move(map.areas));
    publish<gameplay_api::MonsterSpots>(world, std::move(map.monster_spots));
    publish<gameplay_api::ChestSpots>(world, std::move(map.chest_spots));
    publish<gameplay_api::EntryPortalSpots>(world, std::move(map.entry_portals));
    publish<gameplay_api::ExtractionSpots>(world, std::move(map.extraction_spots));
    world.resource<gameplay_api::DungeonEntrances>().entrances = std::move(map.dungeon_entrances);
    world.insert_resource<LoadedArena>(LoadedArena{.id = id});
    return engine_api::CommandOutcome::proceed();
}

}  // namespace

MapBuilder ArenaMaps::get(std::string_view id) const {
    for (const auto& [name, build] : maps) {
        if (name == id) {
            return build;
        }
    }
    return nullptr;
}

std::string ArenaMaps::ids() const {
    std::string text;
    for (const auto& entry : maps) {
        text += text.empty() ? "" : ", ";
        text += entry.first;
    }
    return text;
}

void add_arena_map(engine_api::App& app, std::string id, MapBuilder build) {
    app.world().init_resource<ArenaMaps>();
    auto& maps = app.world().resource<ArenaMaps>();
    if (maps.get(id) != nullptr) {
        throw std::invalid_argument("arena: map id `" + id + "` is already taken (maps: " + maps.ids() +
                                    "); give the game's map another id");
    }
    maps.maps.emplace_back(std::move(id), build);
}

std::string piece_entity_name(std::string_view piece) {
    return "arena/" + std::string(piece);
}

void install_arena(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    app.world().init_resource<ArenaMaps>();
    engine_api::register_command(app, "arena.load", "arena.load <map>", &load_command);
}

}  // namespace retreat::modules_arena
