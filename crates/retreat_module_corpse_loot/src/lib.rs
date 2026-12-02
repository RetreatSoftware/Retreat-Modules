//! Corpse loot (crawler plan phase 4): death leaves a **physical corpse** holding everything the
//! character carried and wore; it must be looted by hand (the bible).
//!
//! - **On a player's death** (the contract's `CombatantDied` of a body playing a saved character,
//!   in `GameplaySystems::Rewards`, where the game is decided): every item of the character's
//!   carried containers (`ContainerKind::is_carried`: bag and equipment) moves in **one** record
//!   batch (`pack_into_record`) into the corpse's record `corpses/<world>` part `c<id>` (the
//!   contract's container format; `<world>` is the contract's `GameWorld`, `<id>` a fresh item uid,
//!   unique across worlds) together with its description part `c<id>-info` (title, place). A crash
//!   leaves the items either on the character or in the corpse. Nothing transfers on the killing
//!   blow.
//! - The corpse is a contract loot pile `loot_corpse_<id>` (look `Corpse`, title "<name>'s corpse")
//!   where the body fell, with the contract's `LootPileRecord`: the `world_loot` window on it saves
//!   to the corpse's record, so taking an item is one atomic write of the corpse and the bag.
//! - **Anyone may loot it at once** (decided with the user 2026-11-28: no killer or party priority),
//!   the dead player's other characters too; one looter at a time (`world_loot`'s rule).
//! - **Lifetime** ([`CorpseLootConfig::lifetime_seconds`], placeholder): when it is over, the
//!   corpse and everything left in it are destroyed (decided with the user 2026-11-28): its records
//!   are deleted in one batch and the pile leaves; an open window closes with it. An emptied corpse
//!   stays until then.
//! - **After a server restart** the corpses of this world come back from their records (with their
//!   full lifetime again: the remaining time is not saved).
//!
//! - **A reset dungeon** (the contract's `DungeonReset`: its gate closed, GDD section 3): the corpses
//!   in that area end at once, as when their lifetime is over.
//!
//! Assertion: `assert.corpses <count>` (corpses this machine sees).

use bevy::ecs::message::MessageCursor;
use bevy::prelude::*;
use retreat_engine_api::serde_json::{Value, json};
use retreat_engine_api::{
    AppCommandExt, CommandArgs, CommandOutcome, CommandResult, NetPose, RecordBatch, RecordKey,
    RecordStore, RemoveNetEntity, RetiredEntity,
};
use retreat_gameplay_api::{
    CharacterSize, CombatFaction, CombatantDied, ContainerId, ContainerKind, DungeonReset,
    GameWorld, GameplaySystems, LootLook, LootPile, LootPileRecord, MapAreas, PlayingCharacter,
    add_gameplay_contract, allocate_item_uids, container_id, is_authority, items_from_record,
    pack_into_record, spawn_loot_pile, ticks_from_seconds,
};

/// The data version of a corpse's description record.
const INFO_VERSION: u32 = 1;

/// Placeholder numbers (insert before adding the plugin to change).
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct CorpseLootConfig {
    /// How long a corpse lies before it and what is left in it are gone.
    pub lifetime_seconds: f32,
    /// How near a character's feet must be to open it (horizontal metres).
    pub reach: f32,
}

impl Default for CorpseLootConfig {
    fn default() -> Self {
        Self {
            lifetime_seconds: 600.0,
            reach: 2.0,
        }
    }
}

/// On a corpse pile, where the game is decided: its records and the ticks it has left.
#[derive(Component, Debug, Clone, PartialEq)]
pub struct Corpse {
    pub items: RecordKey,
    pub info: RecordKey,
    pub ticks_left: u32,
}

/// The world whose corpses were brought back from the records (they are read again when the
/// server's world changes, `account.world`).
#[derive(Resource, Debug, Default)]
struct RestoredWorld(Option<String>);

/// Adds corpses.
pub struct CorpseLootModulePlugin;

impl Plugin for CorpseLootModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<CorpseLootConfig>();
        let config = app.world().resource::<CorpseLootConfig>().clone();
        if !(config.lifetime_seconds.is_finite() && config.lifetime_seconds > 0.0) {
            panic!("invalid CorpseLootConfig: lifetime_seconds must be more than 0");
        }
        if !(config.reach.is_finite() && config.reach > 0.0) {
            panic!("invalid CorpseLootConfig: reach must be more than 0");
        }
        app.init_resource::<RestoredWorld>()
            .register_command(
                "assert.corpses",
                "assert.corpses <count>",
                assert_corpses_command,
            )
            .add_systems(
                FixedUpdate,
                (
                    restore_corpses,
                    make_corpses,
                    end_in_reset_dungeons,
                    age_corpses,
                )
                    .chain()
                    .in_set(GameplaySystems::Rewards),
            );
    }
}

/// The owner of this world's corpse records.
pub fn corpse_record_owner(world: &GameWorld) -> String {
    format!("corpses/{}", world.0)
}

/// The entity name of corpse `id`: `loot_corpse_<id>`.
pub fn corpse_pile_name(id: u64) -> String {
    format!("corpse_{id}")
}

/// Every player who died this tick leaves a corpse (see the module docs).
fn make_corpses(world: &mut World, mut cursor: Local<MessageCursor<CombatantDied>>) {
    let died: Vec<CombatantDied> = cursor
        .read(world.resource::<Messages<CombatantDied>>())
        .copied()
        .collect();
    if !is_authority(world) {
        return;
    }
    for death in died {
        if death.faction != CombatFaction::Player {
            continue;
        }
        let Some(playing) = world.get::<PlayingCharacter>(death.victim).cloned() else {
            continue;
        };
        if let Err(problem) = make_corpse(world, &playing, death.position) {
            error!("corpse_loot: {} left no corpse: {problem}", playing.id.0);
        }
    }
}

fn make_corpse(world: &mut World, playing: &PlayingCharacter, center: Vec3) -> Result<(), String> {
    let config = world.resource::<CorpseLootConfig>().clone();
    let feet = world.resource::<CharacterSize>().feet(center);
    let id = allocate_item_uids(world, 1)?[0].0;
    let owner = corpse_record_owner(world.resource::<GameWorld>());
    let items_key = RecordKey::new(owner.clone(), format!("c{id}"));
    let info_key = RecordKey::new(owner, format!("c{id}-info"));
    let title = format!("{}'s corpse", playing.name);
    // The description first: a corpse record without one is never read back, so its items would be
    // lost; a description without items is skipped.
    if let Some(mut store) = world.get_resource_mut::<RecordStore>() {
        store
            .write(RecordBatch::new().put(
                info_key.clone(),
                INFO_VERSION,
                json!({"title": title, "feet": [feet.x, feet.y, feet.z]}),
            ))
            .map_err(|error| format!("its description cannot be saved: {error}"))?;
    }
    let sources: Vec<ContainerId> = ContainerKind::ALL
        .into_iter()
        .filter(|kind| kind.is_carried())
        .map(|kind| container_id(kind, &playing.id))
        .collect();
    let items = pack_into_record(world, &sources, items_key.clone())?;
    let timestep = world.resource::<Time<Fixed>>().timestep();
    let pile = spawn_loot_pile(
        world,
        &corpse_pile_name(id),
        &title,
        LootLook::Corpse,
        config.reach,
        feet,
        items,
    );
    world.entity_mut(pile).insert((
        LootPileRecord(items_key.clone()),
        Corpse {
            items: items_key,
            info: info_key,
            ticks_left: ticks_from_seconds(config.lifetime_seconds, timestep).max(1),
        },
    ));
    Ok(())
}

/// A dungeon was reset: its corpses end in this tick (`age_corpses` removes them).
fn end_in_reset_dungeons(
    world: &mut World,
    reader: &mut bevy::ecs::system::SystemState<MessageReader<DungeonReset>>,
) {
    let resets: Vec<DungeonReset> = reader
        .get_mut(world)
        .expect("the reset messages are registered")
        .read()
        .cloned()
        .collect();
    if !is_authority(world) || resets.is_empty() {
        return;
    }
    let areas = world.resource::<MapAreas>().clone();
    let mut query = world.query_filtered::<(Entity, &NetPose, &Corpse), (
        Without<RetiredEntity>,
        Without<RemoveNetEntity>,
    )>();
    let ending: Vec<(Entity, Corpse)> = query
        .iter(world)
        .filter(|(_, pose, _)| {
            areas
                .at(pose.translation)
                .is_some_and(|area| resets.iter().any(|reset| reset.area == area.id))
        })
        .map(|(entity, _, corpse)| (entity, corpse.clone()))
        .collect();
    for (entity, mut corpse) in ending {
        corpse.ticks_left = 1;
        world.entity_mut(entity).insert(corpse);
    }
}

/// Corpses count down; at the end the corpse and its records are gone.
fn age_corpses(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    let mut query =
        world.query_filtered::<(Entity, &Name, &Corpse), (Without<RetiredEntity>, Without<RemoveNetEntity>)>();
    let mut corpses: Vec<(String, Entity, Corpse)> = query
        .iter(world)
        .map(|(entity, name, corpse)| (name.to_string(), entity, corpse.clone()))
        .collect();
    corpses.sort_by(|a, b| a.0.cmp(&b.0));
    for (name, entity, mut corpse) in corpses {
        if corpse.ticks_left > 1 {
            corpse.ticks_left -= 1;
            world.entity_mut(entity).insert(corpse);
            continue;
        }
        if let Some(mut store) = world.get_resource_mut::<RecordStore>()
            && let Err(error) = store.write(
                RecordBatch::new()
                    .delete(corpse.items.clone())
                    .delete(corpse.info.clone()),
            )
        {
            error!("corpse_loot: {name} cannot be removed from the records: {error}");
            continue;
        }
        world.entity_mut(entity).insert(RemoveNetEntity);
    }
}

/// Brings back this world's corpses from the records (at startup and when the world changes).
fn restore_corpses(world: &mut World) {
    if !is_authority(world) || !world.contains_resource::<RecordStore>() {
        return;
    }
    let current = world.resource::<GameWorld>().0.clone();
    if world.resource::<RestoredWorld>().0.as_deref() == Some(current.as_str()) {
        return;
    }
    world.resource_mut::<RestoredWorld>().0 = Some(current);
    // Corpses of the world this server was before (none in practice: a server picks its world
    // before anyone plays) leave the world; their records stay.
    let mut old = world.query_filtered::<Entity, (With<Corpse>, Without<RetiredEntity>)>();
    let old: Vec<Entity> = old.iter(world).collect();
    for entity in old {
        world.entity_mut(entity).insert(RemoveNetEntity);
    }
    let owner = corpse_record_owner(world.resource::<GameWorld>());
    let parts = match world.resource::<RecordStore>().parts(&owner) {
        Ok(parts) => parts,
        Err(error) => {
            error!("corpse_loot: the corpses of {owner} cannot be listed: {error}");
            return;
        }
    };
    for part in parts.iter().filter(|part| part.ends_with("-info")) {
        let items_part = part.trim_end_matches("-info").to_string();
        if let Err(problem) = restore_corpse(world, &owner, &items_part, part) {
            error!("corpse_loot: corpse {owner} {items_part} cannot come back: {problem}");
        }
    }
}

fn restore_corpse(
    world: &mut World,
    owner: &str,
    items_part: &str,
    info_part: &str,
) -> Result<(), String> {
    let config = world.resource::<CorpseLootConfig>().clone();
    let items_key = RecordKey::new(owner, items_part);
    let info_key = RecordKey::new(owner, info_part);
    let store = world.resource::<RecordStore>();
    let info = store
        .read(&info_key)
        .map_err(|error| error.to_string())?
        .ok_or("its description is gone")?;
    let Some(items) = store.read(&items_key).map_err(|error| error.to_string())? else {
        // Died while the description was written, before the items moved: nothing was lost.
        return Ok(());
    };
    let id: u64 = items_part
        .trim_start_matches('c')
        .parse()
        .map_err(|_| format!("`{items_part}` is not a corpse record name"))?;
    let title = info
        .data
        .get("title")
        .and_then(Value::as_str)
        .unwrap_or("Corpse")
        .to_string();
    let feet = info
        .data
        .get("feet")
        .and_then(Value::as_array)
        .and_then(|feet| {
            let number = |index: usize| feet.get(index)?.as_f64().map(|n| n as f32);
            Some(Vec3::new(number(0)?, number(1)?, number(2)?))
        })
        .ok_or("its place cannot be read")?;
    let placed = items_from_record(&items.data, &ContainerId(String::new()))?;
    let timestep = world.resource::<Time<Fixed>>().timestep();
    let pile = spawn_loot_pile(
        world,
        &corpse_pile_name(id),
        &title,
        LootLook::Corpse,
        config.reach,
        feet,
        placed.into_iter().map(|placed| placed.item).collect(),
    );
    world.entity_mut(pile).insert((
        LootPileRecord(items_key.clone()),
        Corpse {
            items: items_key,
            info: info_key,
            ticks_left: ticks_from_seconds(config.lifetime_seconds, timestep).max(1),
        },
    ));
    Ok(())
}

/// `assert.corpses <count>`: this machine sees exactly this many corpses.
fn assert_corpses_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let expected: usize = args.parse(0, "count")?;
    let mut piles =
        world.query_filtered::<&LootPile, (Without<RetiredEntity>, Without<RemoveNetEntity>)>();
    let found = piles
        .iter(world)
        .filter(|pile| pile.look == LootLook::Corpse)
        .count();
    if found == expected {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure(format!("{found} corpses are seen, expected {expected}")))
    }
}
