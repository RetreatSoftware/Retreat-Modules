//! How spell bolts look and the ability bar readout. Render only.

use bevy::prelude::*;
use retreat_combat_kit::{local_body, set_readout};
use retreat_engine_api::{
    HideVisuals, NetLocalClient, RemoteInterpolation, RenderSmoothing, SphereVisual, UiHud,
};
use retreat_gameplay_api::{AbilityCatalog, KnownAbilities, Projectile, ProjectileSource};
use retreat_gameplay_api::{ReadoutFact, readout_covered};

use retreat_gameplay_api::AbilityCooldowns;

/// The HUD widget of this machine's ability bar.
pub const ABILITIES_WIDGET: &str = "hud_5_abilities";

/// The caster's own bolt is drawn at the predicted present, others' in the server's past.
pub(crate) fn dress_bolts(
    projectiles: Query<(Entity, Ref<Projectile>)>,
    client: Res<NetLocalClient>,
    mut commands: Commands,
) {
    for (entity, projectile) in &projectiles {
        if projectile.source != ProjectileSource::Ability {
            continue;
        }
        let own = client.0.is_none() || projectile.player.map(|player| player.0) == client.0;
        if projectile.is_added() {
            commands.entity(entity).insert(SphereVisual {
                radius: projectile.radius,
                color: Color::srgb(0.75, 0.5, 1.0),
                glow: 3.0,
            });
            if own {
                commands.entity(entity).insert(RenderSmoothing::default());
            } else {
                commands.entity(entity).insert(RemoteInterpolation);
            }
        }
        if projectile.is_changed() && own {
            if projectile.ended > 0 {
                commands.entity(entity).insert(HideVisuals);
            } else {
                commands.entity(entity).remove::<HideVisuals>();
            }
        }
    }
}

/// "1 Cleave   2 Rally (3 s)" for this machine's character.
pub(crate) fn show_readout(world: &mut World) {
    let line = local_body(world).map(|body| {
        let known = world
            .get::<KnownAbilities>(body)
            .cloned()
            .unwrap_or_default();
        let state = world
            .get::<AbilityCooldowns>(body)
            .cloned()
            .unwrap_or_default();
        let catalog = world.resource::<AbilityCatalog>();
        let tick = world.resource::<Time<Fixed>>().timestep().as_secs_f32();
        let text = if known.0.is_empty() {
            "No abilities yet".to_string()
        } else {
            known
                .0
                .iter()
                .take(crate::ABILITY_SLOTS)
                .enumerate()
                .map(|(index, id)| {
                    let name = catalog.ability(id).map_or(id.as_str(), |a| a.name.as_str());
                    let wait = state.cooldown(id);
                    if wait == 0 {
                        format!("{} {name}", index + 1)
                    } else {
                        format!(
                            "{} {name} ({:.0} s)",
                            index + 1,
                            (wait as f32 * tick).ceil()
                        )
                    }
                })
                .collect::<Vec<_>>()
                .join("   ")
        };
        (text, Color::srgb(0.75, 0.65, 1.0))
    });
    // A HUD module that draws the ability keys itself covers this line (contract
    // `ReadoutsCovered`).
    let line = line.filter(|_| !readout_covered(world, ReadoutFact::Abilities));
    set_readout(&mut world.resource_mut::<UiHud>(), ABILITIES_WIDGET, line);
}
