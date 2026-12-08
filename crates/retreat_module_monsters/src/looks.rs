//! How monsters look: their kind's model (or a capsule) animated by `animate.rs`; a tinted model in
//! its kind's color, red while winding up (an untinted skinned model keeps its own colors: its
//! attack clip is the telegraph); a flash of their swing; drawn from the server's past on clients.
//! Render only.

use std::collections::BTreeMap;

use bevy::prelude::*;
use retreat_engine_api::{
    AnimationSetup, CharacterVisual, ClipPlayback, EffectTime, EntityColor, EntityColorFlat,
    HitFlash, MaterialGlow, MaterialGlowFactor, NetLocalClient, NetReplaying, RemoteInterpolation,
    RenderSmoothing, RetiredEntity, VisualEffect, VisualEffects, WantedArtZones, arc_directions,
};
use retreat_gameplay_api::{CharacterSize, Health, LookAngles, MapAreas};

use crate::animate::MonsterAnimator;
use crate::brain::Mode;
use crate::{Monster, MonsterGlow, MonsterKind, MonsterModel, MonstersConfig, glow_curve_value};

const WINDUP_COLOR: Color = Color::srgb(1.0, 0.15, 0.1);
const SWING_COLOR: Color = Color::srgb(1.0, 0.4, 0.3);

fn kind_color(kind: Option<&MonsterKind>) -> Color {
    kind.map_or(Color::srgb(0.6, 0.6, 0.6), |kind| {
        Color::srgb(kind.color[0], kind.color[1], kind.color[2])
    })
}

/// A monster whose health dropped flashes red then white (the engine's [`HitFlash`]), on every
/// machine, from the shared health. The first sight of a monster is no hit.
// A system: its query is its input.
#[allow(clippy::type_complexity)]
pub(crate) fn flash_hit_monsters(
    monsters: Query<(Entity, &Health), (With<Monster>, Without<RetiredEntity>)>,
    mut seen: Local<BTreeMap<Entity, u32>>,
    mut commands: Commands,
) {
    let mut now = BTreeMap::new();
    for (entity, health) in &monsters {
        if seen
            .get(&entity)
            .is_some_and(|before| health.current() < *before)
        {
            commands.entity(entity).insert(HitFlash);
        }
        now.insert(entity, health.current());
    }
    *seen = now;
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
            && kind.area.is_none()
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
        &'static Transform,
        Option<&'static LookAngles>,
        Option<&'static MonsterAnimator>,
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

/// Scaling plan S2: whether a monster is drawn on this machine. Only where the art of its area is
/// wanted (the engine's [`WantedArtZones`]; an art zone's id is an area's id, the `areas` module's
/// rule), so a machine that holds a dungeon's monsters while its art is freed (a solo game in the
/// city, whose own server keeps the open dungeons) loads no monster model. A monster outside every
/// area, or a game without art zones ([`WantedArtZones::All`]), is always drawn.
pub fn monster_drawn_here(wanted: Option<&WantedArtZones>, area: Option<&str>) -> bool {
    match (wanted, area) {
        (Some(wanted), Some(area)) => wanted.is_wanted(area),
        _ => true,
    }
}

pub(crate) fn dress_monsters(
    monsters: Monsters,
    config: Res<MonstersConfig>,
    client: Res<NetLocalClient>,
    size: Res<CharacterSize>,
    wanted: Option<Res<WantedArtZones>>,
    areas: Option<Res<MapAreas>>,
    mut commands: Commands,
) {
    for (entity, monster, at, look, animator, visual, color, (remote, smoothed, flat)) in &monsters
    {
        let area = areas
            .as_deref()
            .and_then(|areas| areas.at(at.translation))
            .map(|area| area.id.0.as_str());
        if !monster_drawn_here(wanted.as_deref(), area) {
            // Its model and colour go (the engine removes the visual child, so the model is freed).
            if visual.is_some() || color.is_some() {
                commands
                    .entity(entity)
                    .remove::<(CharacterVisual, EntityColor)>();
            }
            continue;
        }
        let kind = config.kind(&monster.kind);
        let model = kind.and_then(|kind| config.model_of(kind));
        let yaw = look.map_or(0.0, |look| look.yaw);
        let body = kind.map_or(*size, |kind| kind.body(*size));
        let wanted = match model {
            None => CharacterVisual { yaw, ..default() },
            Some(model) => model_visual(model, kind, body, yaw, animator),
        };
        let tinted = model.is_none_or(|model| model.tinted);
        let mut entity = commands.entity(entity);
        if visual != Some(&wanted) {
            entity.insert(wanted);
        }
        if tinted {
            let wanted_color = EntityColor(if monster.mode == Mode::Windup {
                WINDUP_COLOR
            } else {
                kind_color(kind)
            });
            if color != Some(&wanted_color) {
                entity.insert(wanted_color);
            }
            if !flat {
                entity.insert(EntityColorFlat);
            }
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

/// A modelled monster's visual: standing on its feet (the body's middle is the entity), facing its
/// look, its animator's clips (none in its first frame: the animator starts next frame).
fn model_visual(
    model: &MonsterModel,
    kind: Option<&MonsterKind>,
    body: CharacterSize,
    yaw: f32,
    animator: Option<&MonsterAnimator>,
) -> CharacterVisual {
    let clips: Vec<ClipPlayback> = animator.map_or_else(
        || vec![ClipPlayback::looping(model.clips.idle.name.clone())],
        |animator| animator.playback(&model.clips),
    );
    CharacterVisual {
        model: Some(model.path.clone()),
        scale: model.scale * kind.map_or(1.0, |kind| kind.scale),
        offset: Vec3::NEG_Y * (body.height / 2.0),
        yaw: yaw + model.yaw,
        clips,
        animation: AnimationSetup {
            clips_from: model.clips_file.clone(),
            masks: model.masks.clone(),
        },
    }
}

/// Drives a model's glowing materials from its clips' glow curves (every machine, render only):
/// the curves of the clips the whole body shows, mixed by weight, set the engine's
/// [`MaterialGlow`] of the full materials (the whole curve) and the dark ones (its dark half).
pub(crate) fn glow_monsters(
    monsters: Query<
        (Entity, &Monster, &MonsterAnimator, Option<&MaterialGlow>),
        Without<RetiredEntity>,
    >,
    config: Res<MonstersConfig>,
    mut commands: Commands,
) {
    for (entity, monster, animator, shown) in &monsters {
        let Some(model) = config
            .kind(&monster.kind)
            .and_then(|kind| config.model_of(kind))
        else {
            continue;
        };
        let Some(glow) = &model.glow else {
            continue;
        };
        let wanted = monster_glow(glow, animator, &model.clips);
        if shown != Some(&wanted) {
            commands.entity(entity).insert(wanted);
        }
    }
}

/// The material glow a monster shows for what its animator plays (whole-body clips only). Pure.
pub fn monster_glow(
    glow: &MonsterGlow,
    animator: &MonsterAnimator,
    clips: &crate::MonsterClips,
) -> MaterialGlow {
    let playing: Vec<(String, f32, f32)> = animator
        .playback(clips)
        .into_iter()
        .filter(|clip| clip.mask.is_none())
        .map(|clip| (clip.clip, clip.weight, clip.time.unwrap_or(0.0)))
        .collect();
    let (full, dark) = glow.factors(glow_curve_value(glow, &playing));
    let full_parts = glow
        .full_materials
        .iter()
        .map(|material| MaterialGlowFactor {
            material: material.clone(),
            factor: full,
        });
    let dark_parts = glow
        .dark_materials
        .iter()
        .map(|material| MaterialGlowFactor {
            material: material.clone(),
            factor: dark,
        });
    let own_parts = glow
        .own_factors(&playing)
        .into_iter()
        .map(|(material, factor)| MaterialGlowFactor { material, factor });
    MaterialGlow(full_parts.chain(dark_parts).chain(own_parts).collect())
}
