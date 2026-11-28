//! Extraction portals (crawler plan phase 4; the bible: extraction portals appear at random places,
//! have a lifetime and are not always present; reaching one returns the character and everything
//! carried to the city).
//!
//! - **Spots** are map data (the contract's `ExtractionSpots`; a spot belongs to the area its feet
//!   are in).
//! - **Opening** (where the game is decided): every [`ExtractionPortalsConfig::check_seconds`],
//!   each dungeon area with fewer than [`ExtractionPortalsConfig::max_open_per_area`] open portals
//!   opens one with a chance of [`ExtractionPortalsConfig::open_chance_percent`] at a random free
//!   spot of that area (seeded dice), so sometimes there is none. A portal is an entity
//!   `extraction_<n>` with [`ExtractionPortal`] (shared) and the contract's `MapMarker`; it closes
//!   after [`ExtractionPortalsConfig::lifetime_seconds`].
//! - **Everyone in the dungeon is told** (decided with the user 2026-11-28): a portal is sent to
//!   every client in its dungeon however far (`NetZoneWide`), so every minimap there shows it, with
//!   an announcement. [`ExtractionPortalsConfig::announced`] off would leave portals to be found by
//!   exploring (only those near receive them).
//! - **Reaching one:** a living character whose feet come within the portal's reach is sent to the
//!   city's arrival point (`city_arrival`) at once, carrying everything it carries (its containers
//!   are its own and stay saved; nothing moves).
//!
//! Commands: `extraction.open_now <spot>` (opens one at once, for scripts and the server; not
//! from clients), `assert.extraction_portals <count>` (portals this machine sees).

use bevy::prelude::*;
use retreat_engine_api::{
    AppCommandExt, AppNetStateExt, BoxVisual, CommandArgs, CommandOutcome, CommandResult, NetPose,
    NetState, NetZoneWide, RemoveNetEntity, RetiredEntity, SimulationRng, VisualMotion,
};
use retreat_gameplay_api::{
    Announcement, AreaId, CharacterSize, ExtractionSpot, ExtractionSpots, GameplaySystems, Health,
    MapAreas, MapMarker, MarkerKind, PlayerId, PlayingCharacter, add_gameplay_contract,
    city_arrival, is_authority, send_character_to, ticks_from_seconds,
};
use serde::{Deserialize, Serialize};

/// Placeholder numbers (insert before adding the plugin to change).
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct ExtractionPortalsConfig {
    /// How often each dungeon may open a portal.
    pub check_seconds: f32,
    /// The chance (0 to 100) that a check opens one.
    pub open_chance_percent: u32,
    /// How long a portal stays open.
    pub lifetime_seconds: f32,
    /// Most portals open at once in one area.
    pub max_open_per_area: u32,
    /// How near a character's feet must come (horizontal metres).
    pub reach: f32,
    /// Tell the whole dungeon (decided with the user: on; see the module docs). Off: only those
    /// near see it.
    pub announced: bool,
}

impl Default for ExtractionPortalsConfig {
    fn default() -> Self {
        Self {
            check_seconds: 30.0,
            open_chance_percent: 50,
            lifetime_seconds: 90.0,
            max_open_per_area: 1,
            reach: 1.5,
            announced: true,
        }
    }
}

/// An open extraction portal (shared, with `NetPose`): its spot, ticks left and reach.
#[derive(Component, Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct ExtractionPortal {
    pub spot: String,
    pub ticks_left: u32,
    pub reach: f32,
}

impl NetState for ExtractionPortal {
    const ID: &'static str = "extraction_portals.portal";
}

/// Adds extraction portals.
pub struct ExtractionPortalsModulePlugin;

impl Plugin for ExtractionPortalsModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<ExtractionPortalsConfig>();
        let config = app.world().resource::<ExtractionPortalsConfig>().clone();
        for (name, value) in [
            ("check_seconds", config.check_seconds),
            ("lifetime_seconds", config.lifetime_seconds),
            ("reach", config.reach),
        ] {
            if !(value.is_finite() && value > 0.0) {
                panic!("invalid ExtractionPortalsConfig: {name} must be more than 0, got {value}");
            }
        }
        if config.open_chance_percent > 100 {
            panic!("invalid ExtractionPortalsConfig: open_chance_percent goes from 0 to 100");
        }
        app.register_net_state::<ExtractionPortal>()
            .init_resource::<PortalClock>()
            .register_command(
                "extraction.open_now",
                "extraction.open_now <spot>",
                open_now_command,
            )
            .register_command(
                "assert.extraction_portals",
                "assert.extraction_portals <count>",
                assert_portals_command,
            )
            .add_systems(
                FixedUpdate,
                (age_portals, open_by_chance, extract_arrivals)
                    .chain()
                    .in_set(GameplaySystems::Drops),
            )
            .add_systems(Update, dress_portals);
    }
}

/// Ticks since the last check, and how many portals were opened (numbers names). Server only.
#[derive(Resource, Debug, Default)]
struct PortalClock {
    ticks: u64,
    opened: u64,
}

/// The areas of `spots` (in map order) and the spots of each.
fn spots_by_area(areas: &MapAreas, spots: &[ExtractionSpot]) -> Vec<(AreaId, Vec<ExtractionSpot>)> {
    let mut grouped: Vec<(AreaId, Vec<ExtractionSpot>)> = Vec::new();
    for spot in spots {
        let Some(area) = areas.at(spot.feet) else {
            continue;
        };
        match grouped.iter_mut().find(|(id, _)| *id == area.id) {
            Some((_, list)) => list.push(spot.clone()),
            None => grouped.push((area.id.clone(), vec![spot.clone()])),
        }
    }
    grouped
}

/// Open portals: entity, portal, position.
fn open_portals(world: &mut World) -> Vec<(Entity, ExtractionPortal, Vec3)> {
    let mut query = world.query_filtered::<(Entity, &Name, &ExtractionPortal, &NetPose), (
        Without<RetiredEntity>,
        Without<RemoveNetEntity>,
    )>();
    let mut found: Vec<(String, Entity, ExtractionPortal, Vec3)> = query
        .iter(world)
        .map(|(entity, name, portal, pose)| {
            (name.to_string(), entity, portal.clone(), pose.translation)
        })
        .collect();
    found.sort_by(|a, b| a.0.cmp(&b.0));
    found
        .into_iter()
        .map(|(_, entity, portal, at)| (entity, portal, at))
        .collect()
}

/// Opens a portal at `spot` (authoritative machine).
fn open_portal(world: &mut World, spot: &ExtractionSpot) {
    let config = world.resource::<ExtractionPortalsConfig>().clone();
    let timestep = world.resource::<Time<Fixed>>().timestep();
    let lifetime = ticks_from_seconds(config.lifetime_seconds, timestep).max(1);
    let number = {
        let mut clock = world.resource_mut::<PortalClock>();
        clock.opened += 1;
        clock.opened
    };
    let mut portal = world.spawn((
        Name::new(format!("extraction_{number}")),
        NetPose::at(spot.feet),
        Transform::from_translation(spot.feet),
        ExtractionPortal {
            spot: spot.name.clone(),
            ticks_left: lifetime,
            reach: config.reach,
        },
        MapMarker {
            kind: MarkerKind::ExtractionPortal,
        },
    ));
    if config.announced {
        portal.insert((
            NetZoneWide,
            Announcement {
                text: "An extraction portal opened".to_string(),
                ticks_left: lifetime,
            },
        ));
    }
}

/// Portals count down and close.
fn age_portals(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    for (entity, mut portal, _) in open_portals(world) {
        if portal.ticks_left <= 1 {
            world.entity_mut(entity).insert(RemoveNetEntity);
            continue;
        }
        portal.ticks_left -= 1;
        let announcement = world.get::<Announcement>(entity).cloned();
        if let Some(mut announcement) = announcement {
            announcement.ticks_left = portal.ticks_left;
            world.entity_mut(entity).insert(announcement);
        }
        world.entity_mut(entity).insert(portal);
    }
}

/// Every check, each dungeon may open a portal by chance (see the module docs).
fn open_by_chance(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    let config = world.resource::<ExtractionPortalsConfig>().clone();
    let timestep = world.resource::<Time<Fixed>>().timestep();
    let every = u64::from(ticks_from_seconds(config.check_seconds, timestep).max(1));
    {
        let mut clock = world.resource_mut::<PortalClock>();
        clock.ticks += 1;
        if !clock.ticks.is_multiple_of(every) {
            return;
        }
    }
    let grouped = spots_by_area(
        world.resource::<MapAreas>(),
        &world.resource::<ExtractionSpots>().0,
    );
    let open = open_portals(world);
    for (_, spots) in grouped {
        let used: Vec<&str> = open
            .iter()
            .filter(|(_, portal, _)| spots.iter().any(|spot| spot.name == portal.spot))
            .map(|(_, portal, _)| portal.spot.as_str())
            .collect();
        if used.len() as u32 >= config.max_open_per_area {
            continue;
        }
        let free: Vec<&ExtractionSpot> = spots
            .iter()
            .filter(|spot| !used.contains(&spot.name.as_str()))
            .collect();
        let mut rng = world.resource_mut::<SimulationRng>();
        let roll = rng.0.next_u64() % 100;
        if roll >= u64::from(config.open_chance_percent) || free.is_empty() {
            continue;
        }
        let pick = (rng.0.next_u64() % free.len() as u64) as usize;
        let spot = free[pick].clone();
        open_portal(world, &spot);
    }
}

/// Living characters that reach an open portal are back in the city.
fn extract_arrivals(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    let portals = open_portals(world);
    if portals.is_empty() {
        return;
    }
    let size = *world.resource::<CharacterSize>();
    let mut bodies = world.query_filtered::<(Entity, &Name, &Transform, Option<&Health>), (
        With<PlayingCharacter>,
        With<PlayerId>,
        Without<RetiredEntity>,
    )>();
    let mut reaching: Vec<(String, Entity)> = bodies
        .iter(world)
        .filter(|(_, _, _, health)| health.is_none_or(|health| health.is_alive()))
        .filter(|(_, _, transform, _)| {
            let feet = size.feet(transform.translation);
            portals
                .iter()
                .any(|(_, portal, at)| at.xz().distance(feet.xz()) <= portal.reach)
        })
        .map(|(entity, name, _, _)| (name.to_string(), entity))
        .collect();
    reaching.sort();
    for (_, body) in reaching {
        let Some(place) = city_arrival(world, Some(body)) else {
            error!("extraction_portals: the map has no home area spawn point to return to");
            return;
        };
        send_character_to(world, body, place);
    }
}

/// A portal: a tall green gate that turns slowly. Render only.
fn dress_portals(portals: Query<Entity, Added<ExtractionPortal>>, mut commands: Commands) {
    for entity in &portals {
        commands.entity(entity).insert((
            BoxVisual {
                // Centered on the floor at the spot: twice as tall as what shows.
                size: Vec3::new(1.4, 5.2, 0.3),
                color: Color::srgb(0.25, 1.0, 0.45),
                glow: 1.5,
            },
            VisualMotion {
                turn: 1.0,
                bob_height: 0.0,
                bob_seconds: 1.0,
            },
        ));
    }
}

/// `extraction.open_now <spot>`: opens a portal at that spot now (where the game is decided).
fn open_now_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let name: String = args.parse(0, "spot")?;
    if !is_authority(world) {
        return Err(args.failure("only the machine that decides the game opens portals"));
    }
    let spots = world.resource::<ExtractionSpots>().0.clone();
    let Some(spot) = spots.iter().find(|spot| spot.name == name) else {
        let known: Vec<&str> = spots.iter().map(|spot| spot.name.as_str()).collect();
        return Err(args.failure(format!(
            "no extraction spot `{name}`; spots: {}",
            if known.is_empty() {
                "none (the map has none)".to_string()
            } else {
                known.join(", ")
            }
        )));
    };
    if open_portals(world)
        .iter()
        .any(|(_, portal, _)| portal.spot == name)
    {
        return Err(args.failure(format!("a portal is already open at `{name}`")));
    }
    open_portal(world, spot);
    Ok(CommandOutcome::Continue)
}

/// `assert.extraction_portals <count>`.
fn assert_portals_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let expected: usize = args.parse(0, "count")?;
    let found = open_portals(world).len();
    if found == expected {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure(format!(
            "{found} extraction portals are seen, expected {expected}"
        )))
    }
}
