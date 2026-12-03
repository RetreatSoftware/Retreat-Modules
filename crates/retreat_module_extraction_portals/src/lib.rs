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
//! - **Using one (the user's reference `World_Interactions_Reference.md`, 2026-12-02):** a living
//!   character within the portal's reach presses F (`extraction.use`, or the "Extraction" panel's
//!   button) and **channels** for [`ExtractionPortalsConfig::channel_seconds`] (4 s, placeholder)
//!   with a progress bar (the contract's `Channel`, drawn by `crawler_hud`); on completion it is
//!   sent to the city's arrival point (`city_arrival`), carrying everything it carries (its
//!   containers are its own and stay saved; nothing moves). Moving, being hit, attacking, dying,
//!   pressing again or the portal closing cancels it with no effect (`channel.rs`). Merely
//!   walking into the portal no longer extracts.
//! - **The boss's portal** (GDD sections 3 and 10): when a dungeon's boss dies (the contract's
//!   `BossDefeated`), a portal `extraction_<n>` (spot `boss_<area>`) opens where it fell, seen by
//!   the whole dungeon but without an announcement of its own (the clear's owner announces it:
//!   `gates`), for
//!   [`ExtractionPortalsConfig::boss_portal_seconds`] (the GDD's 10 min until the gate closes). It
//!   does not count against the chance portals of the area.
//! - **A reset dungeon** (the contract's `DungeonReset`, its gate closed): every portal open in that
//!   area closes.
//! - **Sound** (crawler phase 6): [`ExtractionPortalsConfig::extraction_sound`] (default `None`:
//!   silent), heard where the character arrives in the city when its synced [`Extractions`] rises
//!   (in practice by the traveller: see `sounds.rs`).
//!
//! Commands: `extraction.use` (key F; a player request), `extraction.open_now <spot>` (opens one at once, for scripts and the server; not
//! from clients), `extraction.open_only <spot>` (the same, but first closes every other open
//! portal of the map and keeps one already open at that spot: a scripted scene on a real-time
//! server, where a portal opened by chance would add a second or take the spot; crawler phase 6),
//! `assert.extraction_portals <count>` (portals this machine sees).

mod channel;
mod sounds;

pub use sounds::Extractions;

use bevy::prelude::*;
use retreat_engine_api::{
    AppCommandExt, AppInputExt, AppNetExt, AppNetStateExt, AppUiExt, BoxVisual, CommandArgs,
    CommandOutcome, CommandResult, InputAction, InputKey, NetPose, NetState, NetZoneWide,
    PanelAnchor, PanelDirection, RemoveNetEntity, RetiredEntity, SimulationRng, UiButtonEntry,
    UiPanel, VisualMotion,
};
use retreat_gameplay_api::{
    Announcement, AreaId, BossDefeated, DungeonReset, ExtractionSpot, ExtractionSpots,
    GameplaySystems, MapAreas, MapMarker, MarkerKind, add_gameplay_contract, is_authority,
    ticks_from_seconds,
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
    /// How long extracting is channeled with the progress bar (the user's 4 s, placeholder; 0: at
    /// the press). Moving, being hit, attacking or the portal closing cancels it.
    pub channel_seconds: f32,
    /// How far the feet may drift while channeling before it is cancelled as "moved" (metres).
    pub cancel_move_metres: f32,
    /// Tell the whole dungeon (decided with the user: on; see the module docs). Off: only those
    /// near see it.
    pub announced: bool,
    /// An extraction, heard where the character arrives (`None`: silent).
    pub extraction_sound: Option<retreat_gameplay_api::SoundCue>,
    /// How long the portal that opens where a boss fell stays open (the GDD's 10 min, until its
    /// gate closes).
    pub boss_portal_seconds: f32,
}

impl Default for ExtractionPortalsConfig {
    fn default() -> Self {
        Self {
            check_seconds: 30.0,
            open_chance_percent: 50,
            lifetime_seconds: 90.0,
            max_open_per_area: 1,
            reach: 1.5,
            channel_seconds: 4.0,
            cancel_move_metres: 0.3,
            announced: true,
            extraction_sound: None,
            boss_portal_seconds: 600.0,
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

pub(crate) const PANEL: &str = "extraction_portal";
const PANEL_ENTRIES: &[UiButtonEntry] = &[UiButtonEntry {
    id: "extract",
    label: "Extract [{key:extraction_use}]",
    command_line: "extraction.use",
}];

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
            ("cancel_move_metres", config.cancel_move_metres),
            ("boss_portal_seconds", config.boss_portal_seconds),
        ] {
            if !(value.is_finite() && value > 0.0) {
                panic!("invalid ExtractionPortalsConfig: {name} must be more than 0, got {value}");
            }
        }
        if !(config.channel_seconds.is_finite() && config.channel_seconds >= 0.0) {
            panic!(
                "invalid ExtractionPortalsConfig: channel_seconds must be 0 or more, got {}",
                config.channel_seconds
            );
        }
        if config.open_chance_percent > 100 {
            panic!("invalid ExtractionPortalsConfig: open_chance_percent goes from 0 to 100");
        }
        if let Err(problem) = retreat_gameplay_api::validate_cues([&config.extraction_sound]) {
            panic!("invalid ExtractionPortalsConfig: extraction_sound: {problem}");
        }
        app.register_net_state::<ExtractionPortal>()
            .register_net_state::<Extractions>()
            .init_resource::<PortalClock>()
            .init_resource::<channel::ChannelEvents>()
            .register_command("extraction.use", "extraction.use", channel::use_command)
            .allow_client_command("extraction.use")
            .register_action(InputAction {
                id: "extraction_use",
                command_line: "extraction.use",
                default_keys: &[InputKey::F],
            })
            .register_panel(UiPanel {
                id: PANEL,
                title: Some("Extraction"),
                anchor: PanelAnchor::TopLeft,
                direction: PanelDirection::Column,
                entries: PANEL_ENTRIES,
                visible: false,
            })
            .register_command(
                "extraction.open_now",
                "extraction.open_now <spot>",
                open_now_command,
            )
            .register_command(
                "extraction.open_only",
                "extraction.open_only <spot>",
                open_only_command,
            )
            .register_command(
                "assert.extraction_portals",
                "assert.extraction_portals <count>",
                assert_portals_command,
            )
            .add_systems(
                FixedUpdate,
                (
                    sounds::attach_extractions,
                    age_portals,
                    open_by_chance,
                    open_at_bosses,
                    close_in_reset_dungeons,
                )
                    .chain()
                    .in_set(GameplaySystems::Drops),
            )
            .add_systems(
                FixedUpdate,
                sounds::play_extraction_sounds.after(GameplaySystems::Respawned),
            )
            .add_systems(
                FixedUpdate,
                (channel::read_events, channel::run_channels)
                    .chain()
                    .in_set(GameplaySystems::Rewards),
            )
            .add_systems(Update, (dress_portals, channel::show_panel));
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
pub(crate) fn open_portals(world: &mut World) -> Vec<(Entity, ExtractionPortal, Vec3)> {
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

/// Opens a portal at `spot` (authoritative machine) for the configured lifetime.
fn open_portal(world: &mut World, spot: &ExtractionSpot) {
    let seconds = world.resource::<ExtractionPortalsConfig>().lifetime_seconds;
    open_portal_for(world, spot, seconds, Some("An extraction portal opened"));
}

/// Opens a portal at `spot` for `seconds`, announced with `text` when given (authoritative machine).
/// Every portal is zone-wide when announcing is on, so everyone in the dungeon sees it.
fn open_portal_for(world: &mut World, spot: &ExtractionSpot, seconds: f32, text: Option<&str>) {
    let config = world.resource::<ExtractionPortalsConfig>().clone();
    let timestep = world.resource::<Time<Fixed>>().timestep();
    let lifetime = ticks_from_seconds(seconds, timestep).max(1);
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
        portal.insert(NetZoneWide);
        if let Some(text) = text {
            portal.insert(Announcement::new(text, lifetime));
        }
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

/// A boss died: a portal opens where it fell (authoritative machine). It has no announcement of its
/// own (decided 2026-12-02): the clear is announced by whoever owns it (`gates`: "Boss down: gate
/// closes in 10 min"), and two announcements at once showed only the newest, hiding the gate's.
fn open_at_bosses(
    world: &mut World,
    reader: &mut bevy::ecs::system::SystemState<MessageReader<BossDefeated>>,
) {
    let defeats: Vec<BossDefeated> = reader
        .get_mut(world)
        .expect("the boss messages are registered")
        .read()
        .cloned()
        .collect();
    if !is_authority(world) {
        return;
    }
    let seconds = world
        .resource::<ExtractionPortalsConfig>()
        .boss_portal_seconds;
    for defeat in defeats {
        let spot = ExtractionSpot {
            name: format!("boss_{}", defeat.area.0),
            feet: defeat.feet,
        };
        if open_portals(world)
            .iter()
            .any(|(_, portal, _)| portal.spot == spot.name)
        {
            continue;
        }
        open_portal_for(world, &spot, seconds, None);
    }
}

/// A dungeon was reset (its gate closed): its open portals close (authoritative machine).
fn close_in_reset_dungeons(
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
    for (entity, _, at) in open_portals(world) {
        let reset = areas
            .at(at)
            .is_some_and(|area| resets.iter().any(|reset| reset.area == area.id));
        if reset {
            world.entity_mut(entity).insert(RemoveNetEntity);
        }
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

/// `extraction.open_only <spot>`: after this tick the one open portal is at that spot (module
/// docs); every other one closes now.
fn open_only_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let name: String = args.parse(0, "spot")?;
    let mut kept = false;
    if is_authority(world)
        && world
            .resource::<ExtractionSpots>()
            .0
            .iter()
            .any(|spot| spot.name == name)
    {
        for (entity, portal, _) in open_portals(world) {
            if portal.spot == name {
                kept = true;
            } else {
                world.entity_mut(entity).insert(RemoveNetEntity);
            }
        }
    }
    if kept {
        return Ok(CommandOutcome::Continue);
    }
    open_now_command(
        world,
        &CommandArgs::new(
            "extraction.open_only",
            "extraction.open_only <spot>",
            vec![name],
        ),
    )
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
