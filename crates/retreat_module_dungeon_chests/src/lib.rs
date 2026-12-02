//! Dungeon chests (crawler plan phase 3; decided with the user: opening chests gives experience,
//! every refill of a chest gives experience again to whoever opens it, loot replenishes).
//!
//! Where the game is decided, every chest spot of the map (the contract's `ChestSpots`) has a
//! contract `LootPile` `loot_chest_<spot>` (looks: a chest), filled from its kind's loot table at
//! its item level ([`DungeonChestsConfig::kinds`], game data). The `world_loot` module opens it.
//! - **Every character** that opens it gets the kind's experience once per fill (decided with the
//!   user 2026-11-28; `LootPileOpened` → `XpAwarded`); a refill gives it again to everyone.
//! - The first opening of a fill starts the refill timer ([`ChestKind::refill_seconds`]); when it runs out and
//!   nobody has the chest open, its contents are replaced by a new roll (what was left goes) and
//!   it counts as a new fill.
//!
//! - **A reset dungeon** (the contract's `DungeonReset`: its gate closed, GDD section 3): every chest
//!   in that area fills again at once (a new fill: its experience can be had again), open or not.
//!
//! Commands (scripts): `chests.refill_now` (every chest waiting for a refill, now),
//! `assert.chest_refills <spot> <fills>`.

use bevy::ecs::system::SystemState;
use bevy::prelude::*;
use retreat_engine_api::{
    AppCommandExt, CommandArgs, CommandOutcome, CommandResult, RetiredEntity, SimulationRng,
};
use retreat_gameplay_api::{
    CharacterId, ChestSpot, ChestSpots, DungeonReset, GameplaySystems, GridItem, GridItemCatalog,
    LootLook, LootPile, LootPileOpened, LootTables, MapAreas, PlayingCharacter, SimulationDice,
    XpAwarded, XpSource, add_gameplay_contract, is_authority, roll_loot, set_loot_pile_contents,
    spawn_loot_pile, ticks_from_seconds,
};

/// A kind of dungeon chest (game data; the testbed's are placeholders).
#[derive(Debug, Clone, PartialEq)]
pub struct ChestKind {
    /// Stable id, one word (the map's chest spots name it).
    pub id: String,
    pub title: String,
    pub loot_table: String,
    pub item_level: u32,
    pub xp: u32,
    pub refill_seconds: f32,
}

/// Chest data and placeholder numbers (insert before adding the plugin to change).
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct DungeonChestsConfig {
    pub kinds: Vec<ChestKind>,
    /// How near a player must stand to open a chest.
    pub reach: f32,
}

impl Default for DungeonChestsConfig {
    fn default() -> Self {
        Self {
            kinds: Vec::new(),
            reach: 1.8,
        }
    }
}

/// On a chest's pile (authoritative machine only).
#[derive(Component, Debug, Clone, PartialEq)]
pub struct DungeonChest {
    pub spot: String,
    pub kind: String,
    /// Fills so far (the first fill is 1).
    pub fills: u32,
    /// The characters that got this fill's experience.
    pub xp_given_to: Vec<CharacterId>,
    /// Ticks until the next fill, counting since the first opening of this fill.
    pub refill_in: Option<u32>,
}

/// The pile name of a chest spot.
pub fn chest_pile_name(spot: &str) -> String {
    format!("chest_{spot}")
}

/// Adds dungeon chests. Insert a [`DungeonChestsConfig`] (with kinds) first.
pub struct DungeonChestsModulePlugin;

impl Plugin for DungeonChestsModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<DungeonChestsConfig>()
            .register_command("chests.refill_now", "chests.refill_now", refill_now_command)
            .register_command(
                "assert.chest_refills",
                "assert.chest_refills <spot> <fills>",
                assert_fills_command,
            )
            .add_systems(
                FixedUpdate,
                (
                    place_chests.in_set(GameplaySystems::Act),
                    reward_openings.in_set(GameplaySystems::Rewards),
                    (refill_chests, refill_reset_dungeons)
                        .chain()
                        .in_set(GameplaySystems::Drops),
                ),
            );
    }
}

fn roll(world: &mut World, kind: &ChestKind) -> Vec<GridItem> {
    let tables = world.resource::<LootTables>().clone();
    let Some(table) = tables.table(&kind.loot_table).cloned() else {
        error!(
            "dungeon_chests: kind `{}` names unknown loot table `{}`",
            kind.id, kind.loot_table
        );
        return Vec::new();
    };
    let catalog = world.resource::<GridItemCatalog>().clone();
    world.resource_scope(|_, mut rng: Mut<SimulationRng>| {
        roll_loot(
            &catalog,
            &tables,
            &table,
            kind.item_level,
            &mut SimulationDice(&mut rng),
        )
    })
}

fn chests(world: &mut World) -> Vec<(Entity, DungeonChest)> {
    let mut query = world.query_filtered::<(Entity, &DungeonChest), Without<RetiredEntity>>();
    let mut found: Vec<(Entity, DungeonChest)> = query
        .iter(world)
        .map(|(entity, chest)| (entity, chest.clone()))
        .collect();
    found.sort_by(|a, b| a.1.spot.cmp(&b.1.spot));
    found
}

/// Every chest spot has its chest (authoritative machine).
fn place_chests(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    let spots: Vec<ChestSpot> = world.resource::<ChestSpots>().0.clone();
    if spots.is_empty() {
        return;
    }
    let placed: Vec<String> = chests(world).into_iter().map(|(_, c)| c.spot).collect();
    let config = world.resource::<DungeonChestsConfig>().clone();
    for spot in spots {
        if placed.contains(&spot.name) {
            continue;
        }
        let Some(kind) = config
            .kinds
            .iter()
            .find(|kind| kind.id == spot.kind)
            .cloned()
        else {
            error!(
                "dungeon_chests: spot `{}` names kind `{}`, which DungeonChestsConfig::kinds lacks",
                spot.name, spot.kind
            );
            continue;
        };
        let items = roll(world, &kind);
        let pile = spawn_loot_pile(
            world,
            &chest_pile_name(&spot.name),
            &kind.title,
            LootLook::Chest,
            config.reach,
            spot.feet + Vec3::Y * 0.4,
            items,
        );
        world.entity_mut(pile).insert(DungeonChest {
            spot: spot.name.clone(),
            kind: kind.id.clone(),
            fills: 1,
            xp_given_to: Vec::new(),
            refill_in: None,
        });
    }
}

/// Each character's first opening of a fill gives it experience; the first opening of a fill starts
/// the refill timer.
fn reward_openings(world: &mut World, openings: &mut SystemState<MessageReader<LootPileOpened>>) {
    let opened: Vec<LootPileOpened> = openings
        .get_mut(world)
        .expect("the opening messages are registered")
        .read()
        .copied()
        .collect();
    let config = world.resource::<DungeonChestsConfig>().clone();
    let timestep = world.resource::<Time<Fixed>>().timestep();
    for opening in opened {
        let Some(mut chest) = world.get::<DungeonChest>(opening.pile).cloned() else {
            continue;
        };
        let Some(kind) = config.kinds.iter().find(|kind| kind.id == chest.kind) else {
            continue;
        };
        if chest.refill_in.is_none() {
            chest.refill_in = Some(ticks_from_seconds(kind.refill_seconds, timestep).max(1));
        }
        let character = world
            .get::<PlayingCharacter>(opening.body)
            .map(|playing| playing.id.clone());
        if let Some(character) = character
            && !chest.xp_given_to.contains(&character)
        {
            chest.xp_given_to.push(character);
            if kind.xp > 0 {
                world.write_message(XpAwarded {
                    body: opening.body,
                    amount: kind.xp,
                    source: XpSource::Chest,
                });
            }
        }
        world.entity_mut(opening.pile).insert(chest);
    }
}

/// Refill timers run; a chest whose timer ran out fills again once nobody has it open.
fn refill_chests(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    let config = world.resource::<DungeonChestsConfig>().clone();
    for (pile, mut chest) in chests(world) {
        let Some(left) = chest.refill_in else {
            continue;
        };
        let open = world
            .get::<LootPile>(pile)
            .is_some_and(|shown| shown.opened_by.is_some());
        if left > 0 {
            chest.refill_in = Some(left - 1);
        } else if !open
            && let Some(kind) = config
                .kinds
                .iter()
                .find(|kind| kind.id == chest.kind)
                .cloned()
        {
            let items = roll(world, &kind);
            set_loot_pile_contents(world, pile, items);
            chest.fills += 1;
            chest.xp_given_to.clear();
            chest.refill_in = None;
        }
        world.entity_mut(pile).insert(chest);
    }
}

/// A dungeon was reset: each of its chests fills again now (authoritative machine).
fn refill_reset_dungeons(world: &mut World, reader: &mut SystemState<MessageReader<DungeonReset>>) {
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
    let spots = world.resource::<ChestSpots>().0.clone();
    let config = world.resource::<DungeonChestsConfig>().clone();
    for (pile, mut chest) in chests(world) {
        let in_reset = spots
            .iter()
            .find(|spot| spot.name == chest.spot)
            .and_then(|spot| areas.at(spot.feet))
            .is_some_and(|area| resets.iter().any(|reset| reset.area == area.id));
        let Some(kind) = config
            .kinds
            .iter()
            .find(|kind| kind.id == chest.kind)
            .cloned()
        else {
            continue;
        };
        if !in_reset {
            continue;
        }
        let items = roll(world, &kind);
        set_loot_pile_contents(world, pile, items);
        chest.fills += 1;
        chest.xp_given_to.clear();
        chest.refill_in = None;
        world.entity_mut(pile).insert(chest);
    }
}

/// `chests.refill_now`: every chest waiting for a refill gets it in this tick.
fn refill_now_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    for (pile, mut chest) in chests(world) {
        if chest.refill_in.is_some() {
            chest.refill_in = Some(0);
            world.entity_mut(pile).insert(chest);
        }
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.chest_refills <spot> <fills>`.
fn assert_fills_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let spot: String = args.parse(0, "spot")?;
    let expected: u32 = args.parse(1, "fills")?;
    let chest = chests(world)
        .into_iter()
        .find(|(_, chest)| chest.spot == spot)
        .map(|(_, chest)| chest)
        .ok_or_else(|| args.failure(format!("there is no chest at spot `{spot}`")))?;
    if chest.fills != expected {
        return Err(args.failure(format!(
            "the chest was filled {} times, expected {expected}",
            chest.fills
        )));
    }
    Ok(CommandOutcome::Continue)
}
