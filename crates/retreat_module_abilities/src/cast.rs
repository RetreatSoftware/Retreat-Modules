//! `abilities.cast`, `abilities.slot` and the assertions.

use bevy::prelude::*;
use retreat_combat_kit::{
    Swing, aim_from_view, is_alive, local_body, may_harm, named, power_of, swing_hits,
    view_tick_for,
};
use retreat_engine_api::{
    CommandArgs, CommandError, CommandOutcome, CommandResult, EffectTime, NetInputQueue,
    NetLocalClient, NetPose, RetiredEntity, VisualEffect, VisualEffects, spawn_predicted,
};
use retreat_gameplay_api::{
    AbilityCatalog, AbilityDef, AbilityEffect, ActiveBuffs, Buff, CombatFaction, ForcedMotion,
    Health, HitKind, HitRequested, KnownAbilities, LookAngles, MILLI, Projectile, ProjectileLook,
    ProjectileSource, StatKind, StopSprint, Vitals, actor, character_of, horizontal_axes, refused,
    scaled_damage, ticks_from_seconds, view_direction,
};

use crate::AbilitiesConfig;
use retreat_gameplay_api::AbilityCooldowns;

/// How far above the body's middle a bolt leaves.
const CAST_HEIGHT: f32 = 0.3;

/// What `vitals` lacks to pay `ability` (`None`: it can pay, or there are no pools).
fn missing_cost(vitals: Option<&Vitals>, ability: &AbilityDef) -> Option<&'static str> {
    let vitals = vitals?;
    if vitals.mana_milli < ability.mana * MILLI {
        Some("not enough mana")
    } else if vitals.stamina_milli < ability.stamina * MILLI {
        Some("not enough stamina")
    } else {
        None
    }
}

/// `abilities.cast <ability> <yaw> <pitch> [view_tick]`.
pub(crate) fn cast_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    let has_view = !args.rest(3).is_empty();
    args.expect_count(if has_view { 4 } else { 3 })?;
    let id: String = args.parse(0, "ability")?;
    let yaw: f32 = args.parse(1, "yaw")?;
    let pitch: f32 = args.parse(2, "pitch")?;
    let view_tick: f64 = if has_view {
        args.parse(3, "view_tick")?
    } else {
        0.0
    };
    if !(yaw.is_finite() && pitch.is_finite() && view_tick.is_finite()) {
        return Err(args.failure("the numbers must be finite"));
    }
    let player = actor(world, args)?;
    let Some(body) = character_of(world, player) else {
        return refused(world, args, "the player has no character");
    };
    if !is_alive(world, body) {
        return refused(world, args, "the dead cast nothing");
    }
    let knows = world
        .get::<KnownAbilities>(body)
        .is_some_and(|known| known.0.contains(&id));
    if !knows {
        return refused(world, args, &format!("the character does not know `{id}`"));
    }
    let Some(ability) = world.resource::<AbilityCatalog>().ability(&id).cloned() else {
        return refused(
            world,
            args,
            &format!("there is no ability `{id}` in the data"),
        );
    };
    let Some(mut state) = world.get::<AbilityCooldowns>(body).cloned() else {
        return refused(world, args, "the character has no ability state yet");
    };
    if state.cooldown(&id) > 0 {
        return refused(world, args, &format!("{} is not ready", ability.name));
    }
    if let Some(why) = missing_cost(world.get::<Vitals>(body), &ability) {
        return refused(world, args, why);
    }
    let config = world.resource::<AbilitiesConfig>().clone();
    let timestep = world.resource::<Time<Fixed>>().timestep();
    if let Some(mut vitals) = world.get::<Vitals>(body).copied() {
        let rest = ticks_from_seconds(config.stamina_rest_seconds, timestep);
        vitals.try_spend_mana(ability.mana * MILLI);
        vitals.try_spend_stamina(ability.stamina * MILLI, rest);
        world.entity_mut(body).insert(vitals);
    }
    state.start(&id, ticks_from_seconds(ability.cooldown_seconds, timestep));
    state.casts += 1;
    // Decided with the user 2026-11-28: an ability cancels the sprint and happens.
    world.entity_mut(body).insert((state.clone(), StopSprint));
    let look = ability_look(&ability.effect);
    retreat_gameplay_api::change_shown_actions(world, body, |shown| {
        shown.abilities = shown.abilities.wrapping_add(1);
        shown.ability = look;
    });
    // Ends an arrival protection at once (entry portals, crawler phase 4).
    world.write_message(retreat_gameplay_api::AttackStarted { attacker: body });
    let aim = LookAngles { yaw, pitch };
    let effect = Effect {
        body,
        player: player.0,
        name: world
            .get::<Name>(body)
            .map_or(String::new(), |name| name.to_string()),
        center: world
            .get::<Transform>(body)
            .map_or(Vec3::ZERO, |transform| transform.translation),
        direction: view_direction(aim),
        yaw,
        casts: state.casts,
        view_tick,
    };
    effect.apply(world, &ability, &config);
    Ok(CommandOutcome::Continue)
}

/// How an ability's effect looks on its caster: done to oneself (a heal, a buff) or at others.
pub(crate) fn ability_look(effect: &AbilityEffect) -> retreat_gameplay_api::AbilityLook {
    match effect {
        AbilityEffect::Heal { .. } | AbilityEffect::Buff { .. } => {
            retreat_gameplay_api::AbilityLook::Buff
        }
        AbilityEffect::Strike { .. }
        | AbilityEffect::Burst { .. }
        | AbilityEffect::Bolt { .. }
        | AbilityEffect::Dash { .. } => retreat_gameplay_api::AbilityLook::Cast,
    }
}

/// One cast's caster and aim.
struct Effect {
    body: Entity,
    player: u32,
    name: String,
    center: Vec3,
    direction: Vec3,
    yaw: f32,
    casts: u32,
    view_tick: f64,
}

impl Effect {
    fn apply(&self, world: &mut World, ability: &AbilityDef, config: &AbilitiesConfig) {
        let deciding = world.resource::<NetLocalClient>().0.is_none();
        let timestep = world.resource::<Time<Fixed>>().timestep();
        match ability.effect {
            AbilityEffect::Strike {
                arc_degrees,
                reach,
                damage,
            } => {
                self.flash(world, self.center + self.direction * reach * 0.7, 0.35);
                if deciding {
                    let power = power_of(world, self.body, |stats| stats.melee_power);
                    let swing = Swing {
                        attacker: self.body,
                        origin: self.center,
                        forward: self.direction,
                        arc_degrees,
                        reach,
                        radius: config.strike_radius,
                        rays: (arc_degrees / 12.0).ceil() as u32 + 1,
                        damage: scaled_damage(damage, power),
                        kind: HitKind::Melee,
                    };
                    swing_hits(world, &swing, self.view_tick);
                }
            }
            AbilityEffect::Burst { radius, damage } => {
                self.flash(world, self.center, radius);
                if deciding {
                    let power = power_of(world, self.body, |stats| stats.spell_power);
                    for target in self.combatants_within(world, radius) {
                        world.write_message(HitRequested {
                            target,
                            attacker: Some(self.body),
                            amount: scaled_damage(damage, power),
                            kind: HitKind::Spell,
                            from: self.center,
                        });
                    }
                }
            }
            AbilityEffect::Bolt {
                speed,
                range,
                radius,
                damage,
            } => {
                let power = power_of(world, self.body, |stats| stats.spell_power);
                spawn_predicted(
                    world,
                    "spell",
                    (
                        Projectile {
                            source: ProjectileSource::Ability,
                            look: ProjectileLook::Bolt,
                            shooter: self.name.clone(),
                            player: Some(retreat_gameplay_api::PlayerId(self.player)),
                            velocity: self.direction * speed,
                            radius,
                            damage: scaled_damage(damage, power),
                            kind: HitKind::Spell,
                            range_left: range,
                            ended: 0,
                        },
                        NetPose::at(self.center + Vec3::Y * CAST_HEIGHT),
                    ),
                );
            }
            AbilityEffect::Heal { amount } => {
                let power = power_of(world, self.body, |stats| stats.spell_power);
                if let Some(mut health) = world.get::<Health>(self.body).copied() {
                    health.heal(scaled_damage(amount, power));
                    world.entity_mut(self.body).insert(health);
                }
                self.flash(world, self.center + Vec3::Y * 0.9, 0.3);
            }
            AbilityEffect::Buff {
                stat,
                amount,
                seconds,
            } => {
                let mut buffs = world
                    .get::<ActiveBuffs>(self.body)
                    .cloned()
                    .unwrap_or_default();
                buffs.0.retain(|buff| buff.ability != ability.id);
                buffs.0.push(Buff {
                    ability: ability.id.clone(),
                    stat,
                    amount,
                    ticks_left: ticks_from_seconds(seconds, timestep).max(1),
                });
                buffs.0.sort_by(|a, b| a.ability.cmp(&b.ability));
                world.entity_mut(self.body).insert(buffs);
                self.flash(world, self.center + Vec3::Y * 0.9, 0.3);
            }
            AbilityEffect::Dash { speed, seconds } => {
                let (forward, _) = horizontal_axes(self.yaw);
                world.entity_mut(self.body).insert(ForcedMotion {
                    velocity: forward * speed,
                    ticks_left: ticks_from_seconds(seconds, timestep).max(1),
                });
            }
        }
    }

    /// The living combatants the caster may hurt within `radius` of it, sorted by name.
    fn combatants_within(&self, world: &mut World, radius: f32) -> Vec<Entity> {
        let mut query = world.query_filtered::<(Entity, &Name, &Transform), (
            With<CombatFaction>,
            Without<RetiredEntity>,
        )>();
        let mut near: Vec<(String, Entity)> = query
            .iter(world)
            .filter(|(entity, _, transform)| {
                *entity != self.body && transform.translation.distance(self.center) <= radius
            })
            .map(|(entity, name, _)| (name.to_string(), entity))
            .collect();
        near.sort();
        near.into_iter()
            .map(|(_, entity)| entity)
            .filter(|entity| may_harm(world, Some(self.body), *entity))
            .collect()
    }

    /// A glow where the ability works, once per cast on every machine that runs it.
    fn flash(&self, world: &mut World, at: Vec3, radius: f32) {
        world.resource_mut::<VisualEffects>().play(VisualEffect {
            id: format!("ability/{}/{}", self.name, self.casts),
            position: at,
            radius,
            color: Color::srgb(0.6, 0.75, 1.0),
            glow: 1.5,
            ticks: 8,
            time: EffectTime::Present,
        });
    }
}

/// `abilities.slot <1-4>`: this machine's character casts its n-th known ability where it aims.
pub(crate) fn slot_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let slot: usize = args.parse(0, "slot (1 to 4)")?;
    if !(1..=crate::ABILITY_SLOTS).contains(&slot) {
        return Err(args.failure("give a slot from 1 to 4"));
    }
    let Some(body) = local_body(world).filter(|body| is_alive(world, *body)) else {
        return Ok(CommandOutcome::Continue);
    };
    let Some(id) = world
        .get::<KnownAbilities>(body)
        .and_then(|known| known.0.get(slot - 1).cloned())
    else {
        return Ok(CommandOutcome::Continue);
    };
    let reach = match world
        .resource::<AbilityCatalog>()
        .ability(&id)
        .map(|a| a.effect)
    {
        Some(AbilityEffect::Bolt { range, .. }) => range,
        Some(AbilityEffect::Strike { reach, .. }) => reach,
        _ => 20.0,
    };
    let center = world
        .get::<Transform>(body)
        .map_or(Vec3::ZERO, |transform| transform.translation);
    let view_tick = view_tick_for(world, body);
    let Some(aim) = aim_from_view(
        world,
        body,
        center + Vec3::Y * CAST_HEIGHT,
        reach,
        view_tick,
    ) else {
        return Ok(CommandOutcome::Continue);
    };
    let line = format!("abilities.cast {id} {} {} {view_tick}", aim.yaw, aim.pitch);
    if world.resource::<NetInputQueue>().accepting {
        world.resource_mut::<NetInputQueue>().push(line);
        return Ok(CommandOutcome::Continue);
    }
    // Without a network this machine decides: cast here (a handler cannot run another command
    // line, so the cast's handler is called directly with the same arguments).
    let cast = CommandArgs::new(
        "abilities.cast",
        "abilities.cast <ability> <yaw> <pitch> [view_tick]",
        line.split_whitespace()
            .skip(1)
            .map(str::to_string)
            .collect(),
    );
    cast_command(world, &cast)
}

fn entity(world: &mut World, args: &CommandArgs) -> Result<Entity, CommandError> {
    let name: String = args.parse(0, "entity")?;
    named(world, &name).ok_or_else(|| args.failure(format!("there is no entity `{name}`")))
}

/// `assert.ability_casts <entity> <count>`.
pub(crate) fn assert_casts_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let expected: u32 = args.parse(1, "count")?;
    let body = entity(world, args)?;
    let casts = world
        .get::<AbilityCooldowns>(body)
        .map_or(0, |state| state.casts);
    if casts != expected {
        return Err(args.failure(format!("it cast {casts} times, expected {expected}")));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.buff <entity> <stat> <amount>`: what its buffs add to the stat.
pub(crate) fn assert_buff_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(3)?;
    let stat_id: String = args.parse(1, "stat")?;
    let expected: i32 = args.parse(2, "amount")?;
    let stat = StatKind::from_id(&stat_id).ok_or_else(|| {
        args.failure("the stat is one of strength, agility, intelligence, vitality")
    })?;
    let body = entity(world, args)?;
    let actual = world
        .get::<ActiveBuffs>(body)
        .map_or(0, |buffs| buffs.stats().get(stat));
    if actual != expected {
        return Err(args.failure(format!(
            "its buffs add {actual} {stat_id}, expected {expected}"
        )));
    }
    Ok(CommandOutcome::Continue)
}
