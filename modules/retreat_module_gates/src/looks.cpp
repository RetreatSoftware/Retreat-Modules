// How gates look and the rank text. Render only.
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"

namespace retreat::modules_gates {

namespace {

namespace api = engine_api;

constexpr api::SrgbColor text_panel{0.05F, 0.05F, 0.08F, 0.7F};

[[nodiscard]] float flat_distance(Vec3 a, Vec3 b) {
    const float dx = a.x - b.x;
    const float dz = a.z - b.z;
    return std::sqrt(dx * dx + dz * dz);
}

// The nearest gate within `metres`, nullptr when none (the first of equally near ones).
[[nodiscard]] const SeenGate* nearest_gate(Vec3 feet, float metres, std::span<const SeenGate> gates) {
    const SeenGate* best = nullptr;
    float best_distance = 0.0F;
    for (const SeenGate& seen : gates) {
        const float distance = flat_distance(seen.at, feet);
        if (distance <= metres && (best == nullptr || distance < best_distance)) {
            best = &seen;
            best_distance = distance;
        }
    }
    return best;
}

void require(const std::expected<void, std::string>& done) {
    if (!done) {
        throw api::FatalError("gates: the rank text widget: " + done.error());
    }
}

}  // namespace

std::string rank_text(gameplay_api::GateRank shown, bool cleared) {
    std::string text = "Rank " + std::string(gameplay_api::gate_rank_letter(shown)) + " gate";
    if (cleared) {
        text += " (cleared)";
    }
    return text;
}

std::optional<std::string> nearest_gate_text(Vec3 feet, float metres, std::span<const SeenGate> gates) {
    const SeenGate* found = nearest_gate(feet, metres, gates);
    if (found == nullptr) {
        return std::nullopt;
    }
    return rank_text(found->gate.shown_rank, found->gate.cleared);
}

// A gate: a tall glowing portal in its rank's color, turning slowly.
void dress_gates(api::World& world) {
    std::vector<std::pair<api::Entity, gameplay_api::GateRank>> fresh;
    world.for_each_unordered<const gameplay_api::EntryGate>(
        [&](api::Entity entity, const gameplay_api::EntryGate& gate) {
            if (!world.has<GateDressed>(entity)) {
                fresh.emplace_back(entity, gate.shown_rank);
            }
        });
    const auto colors = world.resource<GatesConfig>().rank_colors;
    for (const auto& [entity, rank] : fresh) {
        world.add<GateDressed>(entity);
        // Centered on the floor at the gate's feet: twice as tall as what shows.
        world.add<api::BoxVisual>(entity, api::BoxVisual{.size = {1.8F, 6.0F, 0.3F},
                                                         .color = colors.at(gameplay_api::gate_rank_index(rank)),
                                                         .glow = 1.6F});
        world.add<api::VisualMotion>(entity, api::VisualMotion{.turn = 0.6F, .bob_height = 0.0F, .bob_seconds = 1.0F});
    }
}

// The rank of the nearest gate shows at the top center while this machine's character is near it.
void show_rank_text(api::World& world) {
    const auto player = gameplay_api::local_player_id(world.resource<api::NetLocalClient>(),
                                                      world.resource<gameplay_api::SoloPlayer>());
    const auto size = world.resource<gameplay_api::CharacterSize>();
    const float metres = world.resource<GatesConfig>().rank_text_metres;
    std::optional<Vec3> feet;
    if (player) {
        if (const auto playing = gameplay_api::playing_body(world, *player)) {
            if (const auto* transform = world.try_get<const api::Transform>(playing->entity)) {
                feet = size.feet(transform->translation);
            }
        }
    }
    std::vector<SeenGate> gates;
    world.for_each_named_in_name_order<const api::NetPose, const gameplay_api::EntryGate>(
        [&](api::Entity entity, const api::NetPose& pose, const gameplay_api::EntryGate& gate) {
            if (!world.has<api::RetiredEntity>(entity) && !world.has<api::RemoveNetEntity>(entity)) {
                gates.push_back({.at = pose.translation, .gate = gate});
            }
        });
    const SeenGate* near = feet ? nearest_gate(*feet, metres, gates) : nullptr;
    const std::string wanted = near != nullptr ? rank_text(near->gate.shown_rank, near->gate.cleared) : std::string();
    api::HudStyle style{.color = api::SrgbColor::white(), .panel = text_panel};
    if (near != nullptr) {
        const Vec3 color =
            world.resource<GatesConfig>().rank_colors.at(gameplay_api::gate_rank_index(near->gate.shown_rank));
        style.color = {color.x, color.y, color.z};
    }
    auto& hud = world.resource<api::UiHud>();
    const auto* state = hud.widget(rank_widget);
    if (state == nullptr) {
        throw api::FatalError("gates: the rank text widget is not registered");
    }
    const bool visible = !wanted.empty();
    if (state->text != wanted) {
        require(hud.set_text(rank_widget, wanted));
    }
    if (hud.widget(rank_widget)->style != style) {
        require(hud.set_style(rank_widget, style));
    }
    if (hud.widget(rank_widget)->visible != visible) {
        require(hud.set_visible(rank_widget, visible));
    }
}

}  // namespace retreat::modules_gates
