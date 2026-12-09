//! Crawler HUD (crawler plan phase 4): what this machine's character is, drawn with the engine's
//! HUD bars and text. Render only: derived every frame from shared contract state, it never changes
//! the game; each part is hidden when its state is absent (no module gives it), so the layout
//! re-flows.
//!
//! - **Bottom center: the vitals, one compact unit** (decided with the user 2026-12-09: four bars of
//!   equal height with "Health 148 / 164" in each were hard to read and took too much room). The
//!   engine stack [`VITALS_STACK`] holds, in one frame from the top: health ([`HEALTH_WIDGET`],
//!   thick, the only one with numbers: "148 / 164", from `Health`), stamina and mana (`Vitals`, thin,
//!   no text) and experience ([`XP_WIDGET`], thinnest, no text, from `CharacterProgress`); a diamond
//!   badge left of it ([`LEVEL_WIDGET`]) shows the level. Each bar's height is
//!   [`CrawlerHudConfig`]; a missing pool (no mana) closes its gap. **Bottom left:** the ability line ([`ABILITIES_WIDGET`]: each known ability with
//!   its key 1 to 4 and "ready" or its cooldown in seconds, from `KnownAbilities`,
//!   `AbilityCooldowns` and the game's `AbilityCatalog`); beside the bars it takes no height from
//!   the item windows (above them it pushed the windows over it, seen in `combat_gear.png`).
//! - The bottom lines (bars and abilities) step aside **while item windows are open** (the engine's
//!   `UiGrids` shows any), so the windows keep the room they need in a short view.
//! - **Middle:** "Protected N s" while the contract's `Protection` lasts ([`PROTECTION_WIDGET`]).
//! - **Bottom center, above the health bar** (ids sort after the bars; the engine has no offset
//!   from the view's middle, and the middle covers the crosshair and the character): the progress
//!   bar of a timed interaction ([`CHANNEL_WIDGET`], the contract's `Channel`: "Extracting 62%")
//!   with, above it for [`CHANNEL_NOTICE_SECONDS`] after it ends
//!   early, why (`ChannelNotice`, [`CHANNEL_NOTICE_WIDGET`]). The channel bar does not step aside
//!   for item windows (opening one does not cancel it).
//! - **Top center:** the newest `Announcement` (least time gone, `Announcement::age_ticks`) this
//!   machine receives in its character's area
//!   ([`ANNOUNCEMENT_WIDGET`]; the engine sends a dungeon's announcements only to those in it).
//!
//! With [`CrawlerHudConfig::cover_text_readouts`] (on by default) the facts drawn here are left out
//! of the phase 3 modules' text readouts at the top right (contract `ReadoutsCovered`): health,
//! stamina and mana, level and experience, abilities. The stats and weapon lines stay there.

use bevy::prelude::*;
use retreat_engine_api::{
    AppHudExt, HudAnchor, HudKind, HudStyle, HudWidget, InputActions, NetLocalClient, NetPose,
    RemoveNetEntity, RetiredEntity, UiGrids, UiHud,
};
use retreat_gameplay_api::{
    AbilityCatalog, AbilityCooldowns, Announcement, Channel, ChannelNotice, CharacterProgress,
    Health, InArea, KnownAbilities, MapAreas, Protection, ReadoutFact, ReadoutsCovered, SoloPlayer,
    Vitals, ability_key_labels, add_gameplay_contract, local_player_id, playing_body,
};

/// The engine stack the vitals bars share (`HudKind::Bar::stack`).
pub const VITALS_STACK: &str = "chud_vitals";
/// The level badge beside the vitals (sorts before the bars; a badge is placed by its stack).
pub const LEVEL_WIDGET: &str = "chud_0_level";
pub const XP_WIDGET: &str = "chud_1_xp";
pub const MANA_WIDGET: &str = "chud_2_mana";
pub const STAMINA_WIDGET: &str = "chud_3_stamina";
pub const HEALTH_WIDGET: &str = "chud_4_health";
pub const ABILITIES_WIDGET: &str = "chud_5_abilities";
pub const CHANNEL_WIDGET: &str = "chud_channel";
pub const CHANNEL_NOTICE_WIDGET: &str = "chud_channel_notice";
pub const PROTECTION_WIDGET: &str = "chud_protection";
/// How long a [`ChannelNotice`] shows after it changes (placeholder).
pub const CHANNEL_NOTICE_SECONDS: f32 = 3.0;
pub const ANNOUNCEMENT_WIDGET: &str = "chud_announcement";

/// Sizes and colors (insert before adding the plugin to change).
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct CrawlerHudConfig {
    /// Width of the vitals bars (all four are as wide).
    pub bar_width: f32,
    /// Height of the health bar (it carries the numbers) and of the channel bar.
    pub bar_height: f32,
    pub stamina_height: f32,
    pub mana_height: f32,
    pub xp_height: f32,
    /// The level badge's width and height.
    pub level_badge_size: f32,
    pub level_color: Color,
    pub health_color: Color,
    pub stamina_color: Color,
    pub mana_color: Color,
    pub xp_color: Color,
    pub channel_color: Color,
    pub channel_width: f32,
    pub bar_background: Color,
    /// The facts this HUD draws are left out of the modules' plain text readouts (contract
    /// `ReadoutsCovered`: health, stamina and mana, level and experience, abilities).
    pub cover_text_readouts: bool,
}

impl Default for CrawlerHudConfig {
    fn default() -> Self {
        Self {
            bar_width: 260.0,
            bar_height: 18.0,
            stamina_height: 7.0,
            mana_height: 7.0,
            xp_height: 4.0,
            level_badge_size: 46.0,
            level_color: Color::srgb(0.95, 0.85, 0.5),
            health_color: Color::srgb(0.78, 0.16, 0.16),
            stamina_color: Color::srgb(0.85, 0.7, 0.15),
            mana_color: Color::srgb(0.2, 0.38, 0.9),
            xp_color: Color::srgb(0.55, 0.3, 0.8),
            channel_color: Color::srgb(0.95, 0.85, 0.35),
            channel_width: 260.0,
            bar_background: Color::srgba(0.05, 0.05, 0.08, 0.75),
            cover_text_readouts: true,
        }
    }
}

/// Adds the crawler HUD.
pub struct CrawlerHudModulePlugin;

impl Plugin for CrawlerHudModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<CrawlerHudConfig>();
        let config = app.world().resource::<CrawlerHudConfig>().clone();
        if config.cover_text_readouts {
            let mut covered = app.world_mut().resource_mut::<ReadoutsCovered>();
            for fact in [
                ReadoutFact::Health,
                ReadoutFact::Vitals,
                ReadoutFact::Progress,
                ReadoutFact::Abilities,
            ] {
                if !covered.covers(fact) {
                    covered.0.push(fact);
                }
            }
        }
        let bar = |height: f32| HudKind::Bar {
            width: config.bar_width,
            height,
            stack: Some(VITALS_STACK),
        };
        let badge = HudKind::Badge {
            size: config.level_badge_size,
            stack: VITALS_STACK,
        };
        for (id, kind) in [
            (LEVEL_WIDGET, badge),
            (XP_WIDGET, bar(config.xp_height)),
            (MANA_WIDGET, bar(config.mana_height)),
            (STAMINA_WIDGET, bar(config.stamina_height)),
            (HEALTH_WIDGET, bar(config.bar_height)),
        ] {
            app.register_hud_widget(HudWidget {
                id,
                anchor: HudAnchor::BottomCenter,
                kind,
                visible: false,
            });
        }
        // Beside the bars, not above them: above, it took the height the item windows need.
        app.register_hud_widget(HudWidget {
            id: ABILITIES_WIDGET,
            anchor: HudAnchor::BottomLeft,
            kind: HudKind::Text { font_size: 18.0 },
            visible: false,
        })
        .register_hud_widget(HudWidget {
            id: CHANNEL_WIDGET,
            anchor: HudAnchor::BottomCenter,
            kind: HudKind::Bar {
                width: config.channel_width,
                height: config.bar_height,
                stack: None,
            },
            visible: false,
        })
        .register_hud_widget(HudWidget {
            id: CHANNEL_NOTICE_WIDGET,
            anchor: HudAnchor::BottomCenter,
            kind: HudKind::Text { font_size: 18.0 },
            visible: false,
        })
        .init_resource::<ChannelNoticeMemory>()
        .register_hud_widget(HudWidget {
            id: PROTECTION_WIDGET,
            anchor: HudAnchor::Center,
            kind: HudKind::Text { font_size: 22.0 },
            visible: false,
        })
        .register_hud_widget(HudWidget {
            id: ANNOUNCEMENT_WIDGET,
            anchor: HudAnchor::TopCenter,
            kind: HudKind::Text { font_size: 18.0 },
            visible: false,
        })
        .add_systems(
            Update,
            show_hud.in_set(retreat_engine_api::UiGridSystems::ReadViews),
        );
    }
}

/// How full a bar of `current` out of `max` is (0 when `max` is 0). Pure.
pub fn bar_fill(current: u32, max: u32) -> f32 {
    if max == 0 {
        0.0
    } else {
        (current as f32 / max as f32).clamp(0.0, 1.0)
    }
}

/// "1 Cleave ready   2 War cry 12 s": each known ability (at most one per key of `keys`) with its key and
/// cooldown, seconds rounded up. Empty without abilities. Pure.
pub fn ability_line(
    known: &[String],
    cooldowns: &AbilityCooldowns,
    catalog: &AbilityCatalog,
    tick_seconds: f32,
    keys: &[String],
) -> String {
    known
        .iter()
        .zip(keys)
        .map(|(id, key)| {
            let name = catalog
                .ability(id)
                .map_or(id.as_str(), |ability| ability.name.as_str());
            let ticks = cooldowns.cooldown(id);
            if ticks == 0 {
                format!("{key} {name} ready")
            } else {
                let seconds = (ticks as f32 * tick_seconds).ceil() as u32;
                format!("{key} {name} {seconds} s")
            }
        })
        .collect::<Vec<_>>()
        .join("   ")
}

/// "Protected 3 s" for `ticks` left (seconds rounded up). Pure.
pub fn protection_line(ticks: u32, tick_seconds: f32) -> String {
    format!(
        "Protected {} s",
        (ticks as f32 * tick_seconds).ceil() as u32
    )
}

/// "Extracting 62%" for a channel: its label and how full it is. Pure.
pub fn channel_line(channel: &Channel) -> String {
    format!(
        "{} {}%",
        channel.action.label(),
        (channel.fraction() * 100.0).floor() as u32
    )
}

/// The last notice serial this machine saw and the ticks it has shown for (render state).
#[derive(Resource, Debug, Default)]
struct ChannelNoticeMemory {
    serial: u32,
    shown_seconds: f32,
}

/// Whether a notice that has shown `shown_seconds` so far still shows. Pure.
pub fn channel_notice_visible(shown_seconds: f32) -> bool {
    shown_seconds < CHANNEL_NOTICE_SECONDS
}

/// One line of the HUD: hidden for `None`, else its text, fill (bars) and colors.
struct Line {
    text: String,
    fill: Option<f32>,
    style: HudStyle,
}

fn show(hud: &mut Mut<UiHud>, id: &str, line: Option<Line>) {
    let Some(line) = line else {
        if hud.widget(id).is_some_and(|state| state.visible) {
            hud.set_visible(id, false).expect("registered");
        }
        return;
    };
    if !hud.has_text(id, &line.text) {
        hud.set_text(id, line.text).expect("registered");
    }
    if let Some(fill) = line.fill
        && !hud.has_fill(id, fill)
    {
        hud.set_fill(id, fill).expect("registered bar");
    }
    if !hud.has_style(id, line.style) {
        hud.set_style(id, line.style).expect("registered");
    }
    if !hud.widget(id).is_some_and(|state| state.visible) {
        hud.set_visible(id, true).expect("registered");
    }
}

/// Every frame: this machine's character's HUD (see the module docs).
fn show_hud(world: &mut World) {
    let config = world.resource::<CrawlerHudConfig>().clone();
    let tick_seconds = world.resource::<Time<Fixed>>().timestep().as_secs_f32();
    let player = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    );
    let body = player
        .and_then(|player| playing_body(world, player))
        .map(|(body, _)| body);
    // While item windows are open the bottom lines step aside: the windows need that room (in a
    // short view such as a browser's 1264 x 625 they ran over the bars, 2026-11-28).
    let windows_open = world
        .get_resource::<UiGrids>()
        .is_some_and(|grids| grids.views().next().is_some());
    let bottom = body.filter(|_| !windows_open);
    let bar = |text: String, fill: f32, color: Color| Line {
        text,
        fill: Some(fill),
        style: HudStyle {
            color,
            panel: Some(config.bar_background),
        },
    };
    let text = |text: String, color: Color| Line {
        text,
        fill: None,
        style: HudStyle {
            color,
            panel: Some(config.bar_background),
        },
    };
    let mut lines: Vec<(&str, Option<Line>)> = Vec::new();
    let health = bottom.and_then(|body| world.get::<Health>(body).copied());
    lines.push((
        HEALTH_WIDGET,
        health.map(|health| {
            bar(
                format!("{} / {}", health.current(), health.max()),
                bar_fill(health.current(), health.max()),
                config.health_color,
            )
        }),
    ));
    let vitals = bottom.and_then(|body| world.get::<Vitals>(body).copied());
    lines.push((
        STAMINA_WIDGET,
        vitals.map(|vitals| {
            bar(
                String::new(),
                bar_fill(vitals.stamina(), vitals.stamina_max),
                config.stamina_color,
            )
        }),
    ));
    lines.push((
        MANA_WIDGET,
        vitals.filter(|vitals| vitals.mana_max > 0).map(|vitals| {
            bar(
                String::new(),
                bar_fill(vitals.mana(), vitals.mana_max),
                config.mana_color,
            )
        }),
    ));
    let progress = bottom.and_then(|body| world.get::<CharacterProgress>(body).cloned());
    lines.push((
        XP_WIDGET,
        progress.as_ref().map(|progress| {
            bar(
                String::new(),
                bar_fill(progress.xp, progress.xp_to_next),
                config.xp_color,
            )
        }),
    ));
    lines.push((
        LEVEL_WIDGET,
        progress.map(|progress| Line {
            text: progress.level.to_string(),
            fill: None,
            style: HudStyle {
                color: config.level_color,
                panel: None,
            },
        }),
    ));
    let known = body
        .and_then(|body| world.get::<KnownAbilities>(body).cloned())
        .unwrap_or_default();
    let cooldowns = body
        .and_then(|body| world.get::<AbilityCooldowns>(body).cloned())
        .unwrap_or_default();
    let abilities = ability_line(
        &known.0,
        &cooldowns,
        world.resource::<AbilityCatalog>(),
        tick_seconds,
        &ability_key_labels(world.get_resource::<InputActions>()),
    );
    lines.push((
        ABILITIES_WIDGET,
        (!abilities.is_empty() && !windows_open).then(|| text(abilities, Color::WHITE)),
    ));
    let channel = body.and_then(|body| world.get::<Channel>(body).copied());
    lines.push((
        CHANNEL_WIDGET,
        channel.map(|channel| Line {
            text: channel_line(&channel),
            fill: Some(channel.fraction()),
            style: HudStyle {
                color: config.channel_color,
                panel: Some(config.bar_background),
            },
        }),
    ));
    let notice = body
        .and_then(|body| world.get::<ChannelNotice>(body).cloned())
        .filter(|notice| !notice.text.is_empty());
    let frame_seconds = world.resource::<Time>().delta_secs();
    let shown = {
        let mut memory = world.resource_mut::<ChannelNoticeMemory>();
        match &notice {
            Some(notice) if notice.serial != memory.serial => {
                memory.serial = notice.serial;
                memory.shown_seconds = 0.0;
            }
            Some(_) => memory.shown_seconds += frame_seconds,
            None => {}
        }
        channel_notice_visible(memory.shown_seconds)
    };
    lines.push((
        CHANNEL_NOTICE_WIDGET,
        notice
            .filter(|_| shown && channel.is_none())
            .map(|notice| text(notice.text, Color::srgb(1.0, 0.75, 0.3))),
    ));
    let protection = body.and_then(|body| world.get::<Protection>(body).copied());
    lines.push((
        PROTECTION_WIDGET,
        protection.map(|protection| {
            text(
                protection_line(protection.ticks_left, tick_seconds),
                Color::srgb(0.55, 0.85, 1.0),
            )
        }),
    ));
    let area = body
        .and_then(|body| world.get::<InArea>(body).cloned())
        .and_then(|area| world.resource::<MapAreas>().get(&area.0.0).cloned());
    let announcement = area.and_then(|area| {
        let mut query = world.query_filtered::<(&Announcement, &NetPose), (
            Without<RetiredEntity>,
            Without<RemoveNetEntity>,
        )>();
        query
            .iter(world)
            .filter(|(_, pose)| area.contains(pose.translation))
            // The newest (least time gone), not the longest-lived: a long extraction notice must
            // not hide a later arrival.
            .min_by_key(|(announcement, _)| (announcement.age_ticks(), announcement.text.clone()))
            .map(|(announcement, _)| announcement.text.clone())
    });
    lines.push((
        ANNOUNCEMENT_WIDGET,
        announcement.map(|announcement| text(announcement, Color::srgb(1.0, 0.85, 0.4))),
    ));
    let mut hud = world.resource_mut::<UiHud>();
    for (id, line) in lines {
        show(&mut hud, id, line);
    }
}
