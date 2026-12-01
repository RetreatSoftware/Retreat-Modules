//! How monsters look: the model (or a capsule) in their kind's color, red while winding up, a
//! flash of their swing, drawn from the server's past on clients. Render only.

use std::collections::BTreeMap;

use bevy::prelude::*;
use retreat_engine_api::{
    CharacterVisual, ClipPlayback, EffectTime, EntityColor, EntityColorFlat, NetLocalClient,
    NetReplaying, PhysicsVelocity, RemoteInterpolation, RenderSmoothing, RetiredEntity,
    VisualEffect, VisualEffects, arc_directions,
};
use retreat_gameplay_api::{CharacterSize, LookAngles};

use crate::brain::Mode;
use crate::{Monster, MonsterKind, MonstersConfig};

const WINDUP_COLOR: Color = Color::srgb(1.0, 0.15, 0.1);
const SWING_COLOR: Color = Color::srgb(1.0, 0.4, 0.3);
/// Moving faster than this plays the walk clip.
const WALKING_SPEED: f32 = 0.3;

fn kind_color(kind: Option<&MonsterKind>) -> Color {
    kind.map_or(Color::srgb(0.6, 0.6, 0.6), |kind| {
        Color::srgb(kind.color[0], kind.color[1], kind.color[2])
    })
}

/// Shows a monster's swing (every machine that sees it: the server shows it at once).
pub(crate) fn play_swing(
    world: &mut World,
    name: &str,
    origin: Vec3,
    forward: Vec3,
    kind: &MonsterKind,
    swings: u32,
) {
    let time = if world.resource::<NetLocalClient>().0.is_some() {
        EffectTime::RemoteView
    } else {
        EffectTime::Present
    };
    let mut effects = world.resource_mut::<VisualEffects>();
    for (index, direction) in arc_directions(forward, Vec3::Y, kind.attack.arc_degrees, 5)
        .into_iter()
        .enumerate()
    {
        effects.play(VisualEffect {
            id: format!("monster_swing/{name}/{swings}/{index}"),
            position: origin + direction * kind.attack.reach * 0.8,
            radius: 0.15,
            color: SWING_COLOR,
            glow: 1.5,
            ticks: 8,
            time,
        });
    }
}

/// Clients learn of swings from the count (the first sight is silent).
pub(crate) fn show_swings(world: &mut World, mut seen: Local<BTreeMap<String, u32>>) {
    if world.resource::<NetReplaying>().0 || world.resource::<NetLocalClient>().0.is_none() {
        return;
    }
    let config = world.resource::<MonstersConfig>().clone();
    let mut query = world
        .query_filtered::<(&Name, &Monster, &Transform, &LookAngles), Without<RetiredEntity>>();
    let monsters: Vec<(String, Monster, Vec3, f32)> = query
        .iter(world)
        .map(|(name, monster, transform, look)| {
            (
                name.to_string(),
                monster.clone(),
                transform.translation,
                look.yaw,
            )
        })
        .collect();
    for (name, monster, at, yaw) in monsters {
        let before = seen.insert(name.clone(), monster.swings);
        if before.is_some_and(|before| monster.swings > before)
            && let Some(kind) = config.kind(&monster.kind)
        {
            let (forward, _) = retreat_gameplay_api::horizontal_axes(yaw);
            play_swing(world, &name, at, forward, &kind.clone(), monster.swings);
        }
    }
}

type Monsters<'w, 's> = Query<
    'w,
    's,
    (
        Entity,
        &'static Monster,
        Option<&'static LookAngles>,
        Option<&'static PhysicsVelocity>,
        Option<&'static CharacterVisual>,
        Option<&'static EntityColor>,
        (
            Has<RemoteInterpolation>,
            Has<RenderSmoothing>,
            Has<EntityColorFlat>,
        ),
    ),
    Without<RetiredEntity>,
>;

pub(crate) fn dress_monsters(
    monsters: Monsters,
    config: Res<MonstersConfig>,
    client: Res<NetLocalClient>,
    size: Res<CharacterSize>,
    mut commands: Commands,
) {
    for (entity, monster, look, velocity, visual, color, (remote, smoothed, flat)) in &monsters {
        let kind = config.kind(&monster.kind);
        let yaw = look.map_or(0.0, |look| look.yaw);
        let scale = kind.map_or(1.0, |kind| kind.scale);
        let moving = velocity.is_some_and(|velocity| velocity.linear.xz().length() > WALKING_SPEED);
        let wanted = match &config.model {
            None => CharacterVisual { yaw, ..default() },
            Some(model) => CharacterVisual {
                model: Some(model.path.clone()),
                scale: model.scale * scale,
                offset: Vec3::NEG_Y * (size.height / 2.0),
                yaw: yaw + model.yaw,
                clips: vec![ClipPlayback::looping(if moving {
                    model.walk_clip.clone()
                } else {
                    model.idle_clip.clone()
                })],
                ..default()
            },
        };
        let wanted_color = EntityColor(if monster.mode == Mode::Windup {
            WINDUP_COLOR
        } else {
            kind_color(kind)
        });
        let mut entity = commands.entity(entity);
        if visual != Some(&wanted) {
            entity.insert(wanted);
        }
        if color != Some(&wanted_color) {
            entity.insert(wanted_color);
        }
        if !flat {
            entity.insert(EntityColorFlat);
        }
        if client.0.is_some() {
            if !remote {
                entity.insert(RemoteInterpolation);
            }
        } else if !smoothed {
            entity.insert(RenderSmoothing::default());
        }
    }
}
