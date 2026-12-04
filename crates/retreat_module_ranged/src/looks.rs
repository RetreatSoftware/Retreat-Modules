//! How arrows and bolts look, the readout and the crosshair. Render only; safe to run again on a
//! re-added projectile.

use bevy::prelude::*;
use retreat_combat_kit::{is_alive, local_body, set_readout};
use retreat_engine_api::{
    HideVisuals, NetLocalClient, RemoteInterpolation, RenderSmoothing, SphereVisual, UiHud,
};
use retreat_gameplay_api::{Projectile, ProjectileLook, ProjectileSource, WeaponStyle};

use crate::RangedConfig;
use crate::commands::ranged_weapon;

/// The HUD widget of this machine's bow or staff.
pub const RANGED_WIDGET: &str = "hud_7_ranged";
/// The crosshair while a bow or staff is held.
pub const CROSSHAIR_WIDGET: &str = "ranged_crosshair";

/// The shooter's own projectile is drawn at the predicted present, others' in the server's past.
pub(crate) fn dress_projectiles(
    projectiles: Query<(Entity, Ref<Projectile>)>,
    config: Res<RangedConfig>,
    client: Res<NetLocalClient>,
    mut commands: Commands,
) {
    for (entity, projectile) in &projectiles {
        if projectile.source != ProjectileSource::Ranged {
            continue;
        }
        let own = client.0.is_none() || projectile.player.map(|player| player.0) == client.0;
        if projectile.is_added() {
            let look = match projectile.look {
                ProjectileLook::Arrow => SphereVisual {
                    radius: config.arrow_radius * 1.5,
                    color: Color::srgb(0.9, 0.8, 0.5),
                    glow: 0.5,
                },
                ProjectileLook::Bolt => SphereVisual {
                    radius: config.bolt_radius,
                    color: Color::srgb(0.4, 0.6, 1.0),
                    glow: 2.5,
                },
                // Not this module's: only `ProjectileSource::Ranged` reaches here.
                ProjectileLook::Spit => continue,
            };
            commands.entity(entity).insert(look);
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

pub(crate) fn show_readout(world: &mut World) {
    let body = local_body(world).filter(|body| is_alive(world, *body));
    let weapon = body.and_then(|body| ranged_weapon(world, body));
    let line = weapon.as_ref().map(|(name, profile)| {
        let cost = if profile.style == WeaponStyle::Staff {
            format!("{} mana a bolt", profile.cost)
        } else {
            format!("{} stamina a shot", profile.cost)
        };
        (format!("{name} ({cost})"), Color::srgb(0.9, 0.9, 0.75))
    });
    let mut hud = world.resource_mut::<UiHud>();
    set_readout(&mut hud, RANGED_WIDGET, line);
    let crosshair = weapon.is_some();
    if hud
        .widget(CROSSHAIR_WIDGET)
        .is_some_and(|state| state.visible)
        != crosshair
    {
        hud.set_visible(CROSSHAIR_WIDGET, crosshair)
            .expect("registered");
    }
}
