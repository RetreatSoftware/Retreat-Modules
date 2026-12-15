// How spell bolts look and the ability bar readout (port of `looks.rs`). Render only.
#include <cmath>
#include <format>
#include <optional>
#include <string>

#include "internal.hpp"
#include "retreat_combat_kit/readout.hpp"
#include "retreat_combat_kit/who.hpp"
#include "retreat_coresdk_math/scalar.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/render_smoothing.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_gameplay_api/progression.hpp"
#include "retreat_gameplay_api/projectile.hpp"
#include "retreat_gameplay_api/readouts.hpp"

namespace retreat::modules_abilities {

// The caster's own bolt is drawn at the predicted present, others' in the server's past.
void dress_bolts(engine_api::World& world) {
    const engine_api::NetLocalClient client = world.resource<const engine_api::NetLocalClient>();
    world.for_each_named_in_name_order<const gameplay_api::Projectile>(
        [&](engine_api::Entity entity, const gameplay_api::Projectile& projectile) {
            if (projectile.source != gameplay_api::ProjectileSource::Ability) {
                return;
            }
            const bool own = !client.client_id.has_value() ||
                             (projectile.player.has_value() && projectile.player->value == *client.client_id);
            if (!world.has<engine_api::SphereVisual>(entity)) {
                world.add<engine_api::SphereVisual>(
                    entity,
                    engine_api::SphereVisual{.radius = projectile.radius, .color = {0.75F, 0.5F, 1.0F}, .glow = 3.0F});
                if (own) {
                    world.add<engine_api::RenderSmoothing>(entity);
                } else {
                    world.add<engine_api::RemoteInterpolation>(entity);
                }
            }
            if (own) {
                const bool hidden = world.has<engine_api::HideVisuals>(entity);
                if (projectile.ended > 0 && !hidden) {
                    world.add<engine_api::HideVisuals>(entity);
                } else if (projectile.ended == 0 && hidden) {
                    world.remove<engine_api::HideVisuals>(entity);
                }
            }
        });
}

// "1 Cleave   2 Rally (3 s)" for this machine's character.
void show_readout(engine_api::World& world) {
    std::optional<combat_kit::ReadoutLine> line;
    if (const auto body = combat_kit::local_body(world)) {
        gameplay_api::KnownAbilities known;
        if (const auto* found = world.try_get<const gameplay_api::KnownAbilities>(*body)) {
            known = *found;
        }
        gameplay_api::AbilityCooldowns state;
        if (const auto* found = world.try_get<const gameplay_api::AbilityCooldowns>(*body)) {
            state = *found;
        }
        const auto& catalog = world.resource<const gameplay_api::AbilityCatalog>();
        const float tick = world.resource<const engine_api::FixedTime>().timestep_seconds();
        const std::vector<std::string> keys =
            gameplay_api::ability_key_labels(world.try_resource<engine_api::InputActions>());
        std::string text;
        if (known.abilities.empty()) {
            text = "No abilities yet";
        } else {
            for (std::size_t index = 0; index < known.abilities.size() && index < keys.size(); ++index) {
                const std::string& id = known.abilities[index];
                const auto* ability = catalog.ability(id);
                const std::string& name = ability != nullptr ? ability->name : id;
                const std::uint32_t wait = state.cooldown(id);
                if (!text.empty()) {
                    text += "   ";
                }
                if (wait == 0) {
                    text += std::format("{} {}", keys[index], name);
                } else {
                    text += std::format("{} {} ({} s)", keys[index], name,
                                        coresdk_math::to_i32_truncated(std::ceil(static_cast<float>(wait) * tick)));
                }
            }
        }
        line = combat_kit::ReadoutLine{.text = text, .color = engine_api::SrgbColor(0.75F, 0.65F, 1.0F)};
    }
    // A HUD module that draws the ability keys itself covers this line (contract ReadoutsCovered).
    if (gameplay_api::readout_covered(world, gameplay_api::ReadoutFact::Abilities)) {
        line.reset();
    }
    combat_kit::set_readout(world.resource<engine_api::UiHud>(), abilities_widget, line);
}

}  // namespace retreat::modules_abilities
