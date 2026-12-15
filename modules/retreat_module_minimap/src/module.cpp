#include "retreat_module_minimap/module.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/ui_grid.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"

namespace retreat::modules_minimap {

namespace {

// The fixed boxes of the world: center and half extents.
[[nodiscard]] std::vector<WallBox> fixed_boxes(engine_api::World& world) {
    std::vector<WallBox> boxes;
    world.for_each_unordered<const engine_api::PhysicsBody, const engine_api::Transform>(
        [&](engine_api::Entity, const engine_api::PhysicsBody& body, const engine_api::Transform& transform) {
            if (body.kind != engine_api::PhysicsBodyKind::Fixed ||
                body.shape.type != engine_api::PhysicsShapeType::Cuboid) {
                return;
            }
            boxes.push_back(WallBox{.center = {transform.translation.x + body.shape_offset.x,
                                               transform.translation.y + body.shape_offset.y,
                                               transform.translation.z + body.shape_offset.z},
                                    .half = {body.shape.half_extents.x * transform.scale.x,
                                             body.shape.half_extents.y * transform.scale.y,
                                             body.shape.half_extents.z * transform.scale.z}});
        });
    // Storage order depends on history: a fixed order keeps the map equal from frame to frame.
    std::ranges::stable_sort(boxes, [](const WallBox& a, const WallBox& b) {
        return std::tie(a.center.x, a.center.z, a.center.y, a.half.x, a.half.z, a.half.y) <
               std::tie(b.center.x, b.center.z, b.center.y, b.half.x, b.half.z, b.half.y);
    });
    return boxes;
}

void hide(engine_api::UiHud& hud) {
    const auto* state = hud.widget(minimap_widget);
    if (state != nullptr && state->visible) {
        static_cast<void>(hud.set_visible(minimap_widget, false).value());
    }
}

// Every frame: the map of this machine's character's area, or hidden.
void draw_minimap(engine_api::World& world) {
    const MinimapConfig config = world.resource<MinimapConfig>();
    const auto player = gameplay_api::local_player_id(world.resource<engine_api::NetLocalClient>(),
                                                      world.resource<gameplay_api::SoloPlayer>());
    const auto playing = player ? gameplay_api::playing_body(world, *player) : std::nullopt;
    std::optional<gameplay_api::Area> area;
    if (playing) {
        if (const auto* in_area = world.try_get<const gameplay_api::InArea>(playing->entity)) {
            if (const gameplay_api::Area* found = world.resource<gameplay_api::MapAreas>().get(in_area->area.value)) {
                area = *found;
            }
        }
    }
    const auto* grids = world.try_resource<engine_api::UiGrids>();
    const bool windows_open = grids != nullptr && !grids->empty();
    auto& hud = world.resource<engine_api::UiHud>();
    if (!playing || !area || windows_open) {
        hide(hud);
        return;
    }
    const auto size = world.resource<gameplay_api::CharacterSize>();
    const auto* transform = world.try_get<const engine_api::Transform>(playing->entity);
    const gameplay_api::Vec3 me = transform != nullptr ? size.feet(transform->translation) : gameplay_api::Vec3{};
    const std::vector<WallBox> boxes = fixed_boxes(world);
    engine_api::HudMap map{.rects = wall_rects(*area, boxes, config.wall_min_height, config.wall_color), .markers = {}};
    struct Mark {
        std::string name;
        gameplay_api::MarkerKind kind;
        gameplay_api::Vec3 at;
    };
    std::vector<Mark> marks;
    world.for_each_named_in_name_order<const gameplay_api::MapMarker, const engine_api::NetPose>(
        [&](engine_api::Entity entity, const gameplay_api::MapMarker& marker, const engine_api::NetPose& pose) {
            if (world.has<engine_api::RetiredEntity>(entity) || world.has<engine_api::RemoveNetEntity>(entity) ||
                !area->contains(pose.translation)) {
                return;
            }
            marks.push_back(Mark{.name = std::string(world.name_of(entity).value_or("")),
                                 .kind = marker.kind,
                                 .at = pose.translation});
        });
    // In the byte order of the names, as Rust sorted them.
    std::ranges::stable_sort(marks, [](const Mark& a, const Mark& b) { return a.name < b.name; });
    for (const Mark& mark : marks) {
        const std::pair<float, engine_api::SrgbColor>* look = &config.entrance_mark;
        switch (mark.kind) {
            case gameplay_api::MarkerKind::EntrancePortal:
                look = &config.entrance_mark;
                break;
            case gameplay_api::MarkerKind::ExtractionPortal:
                look = &config.extraction_mark;
                break;
            case gameplay_api::MarkerKind::KillReveal:
                look = &config.kill_reveal_mark;
                break;
            case gameplay_api::MarkerKind::PartyMember:
                look = &config.party_mark;
                break;
        }
        map.markers.push_back(
            engine_api::HudMapMarker{.at = map_point(*area, mark.at), .size = look->first, .color = look->second});
    }
    map.markers.push_back(engine_api::HudMapMarker{
        .at = map_point(*area, me), .size = config.self_mark.first, .color = config.self_mark.second});
    const engine_api::HudStyle style{.color = engine_api::SrgbColor::white(), .panel = config.background};
    const auto* state = hud.widget(minimap_widget);
    if (state == nullptr || !(state->map == map)) {
        static_cast<void>(hud.set_map(minimap_widget, std::move(map)).value());
        state = hud.widget(minimap_widget);
    }
    if (!(state->style == style)) {
        static_cast<void>(hud.set_style(minimap_widget, style).value());
    }
    if (!state->visible) {
        static_cast<void>(hud.set_visible(minimap_widget, true).value());
    }
}

}  // namespace

void install_minimap(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    const MinimapConfig config = app.world().init_resource<MinimapConfig>();
    if (!(std::isfinite(config.size) && config.size > 0.0F)) {
        throw engine_api::FatalError(std::format("invalid MinimapConfig: size must be more than 0, got {}",
                                                 engine_api::display_number(config.size)));
    }
    engine_api::register_hud_widget(app, {.id = std::string(minimap_widget),
                                          .anchor = engine_api::HudAnchor::BottomRight,
                                          .kind = engine_api::HudKind::map(config.size),
                                          .visible = false});
    app.add_system(engine_api::Schedule::Update,
                   engine_api::system_desc("minimap.draw_minimap", &draw_minimap, {}, {},
                                           {std::string(engine_api::read_grid_views_set)}));
}

}  // namespace retreat::modules_minimap
