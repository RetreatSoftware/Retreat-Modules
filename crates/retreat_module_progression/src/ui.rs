//! What this machine shows: the readouts and the panels. Render only.

use bevy::prelude::*;
use retreat_combat_kit::set_readout;
use retreat_engine_api::{NetLocalClient, UiButtonEntry, UiHud, UiPanels};
use retreat_gameplay_api::{
    CharacterProgress, CharacterStats, ClassCatalog, SoloPlayer, local_player_id, playing_body,
};
use retreat_gameplay_api::{ReadoutFact, readout_covered};

use crate::{CLASS_PANEL, ProgressionConfig, TEST_PANEL};

/// The HUD widget of this machine's level and experience.
pub const PROGRESS_WIDGET: &str = "hud_3_progress";
/// The HUD widget of this machine's stats.
pub const STATS_WIDGET: &str = "hud_4_stats";

/// Panel entries live as long as the app; made once at startup from the data.
fn leak(text: String) -> &'static str {
    Box::leak(text.into_boxed_str())
}

/// The test panel's buttons.
pub(crate) fn test_entries(amount: u32) -> &'static [UiButtonEntry] {
    Box::leak(Box::new([UiButtonEntry {
        id: "xp",
        label: leak(format!("Get {amount} XP (test)")),
        command_line: leak(format!("progression.test_xp {amount}")),
    }]))
}

/// One button per class of the data, in its order.
pub(crate) fn class_entries(classes: &ClassCatalog) -> &'static [UiButtonEntry] {
    let entries: Vec<UiButtonEntry> = classes
        .classes
        .iter()
        .map(|class| UiButtonEntry {
            id: leak(class.id.clone()),
            label: leak(class.name.clone()),
            command_line: leak(format!("progression.choose_class {}", class.id)),
        })
        .collect();
    Box::leak(entries.into_boxed_slice())
}

/// The progress and stats of this machine's character.
fn local_state(world: &mut World) -> Option<(CharacterProgress, Option<CharacterStats>)> {
    let player = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    )?;
    let (body, _) = playing_body(world, player)?;
    let progress = world.get::<CharacterProgress>(body)?.clone();
    Some((progress, world.get::<CharacterStats>(body).copied()))
}

pub(crate) fn show_readouts(world: &mut World) {
    let state = local_state(world);
    let classes = world.resource::<ClassCatalog>().clone();
    let progress_line = state.as_ref().map(|(progress, _)| {
        let class = progress
            .class
            .as_deref()
            .and_then(|id| classes.class(id))
            .map_or("Adventurer", |class| class.name.as_str());
        let xp = if progress.xp_to_next == 0 {
            "highest level".to_string()
        } else {
            format!("XP {} / {}", progress.xp, progress.xp_to_next)
        };
        (
            format!("Level {} {class}   {xp}", progress.level),
            Color::srgb(1.0, 0.85, 0.4),
        )
    });
    let show_stats_line = world.resource::<ProgressionConfig>().show_stats_line;
    let stats_line = state
        .as_ref()
        .filter(|_| show_stats_line)
        .and_then(|(_, stats)| *stats)
        .map(|stats| (stats.stats.describe(), Color::srgb(0.85, 0.85, 0.85)));
    // A HUD module that draws level and experience itself covers that line (contract
    // `ReadoutsCovered`); the stats line stays.
    let progress_line = progress_line.filter(|_| !readout_covered(world, ReadoutFact::Progress));
    let mut hud = world.resource_mut::<UiHud>();
    set_readout(&mut hud, PROGRESS_WIDGET, progress_line);
    set_readout(&mut hud, STATS_WIDGET, stats_line);
}

pub(crate) fn show_panels(world: &mut World) {
    let state = local_state(world);
    let choose_at = world.resource::<ClassCatalog>().choose_at_level;
    let has_classes = !world.resource::<ClassCatalog>().classes.is_empty();
    let choosing = has_classes
        && state
            .as_ref()
            .is_some_and(|(progress, _)| progress.class.is_none() && progress.level >= choose_at);
    let testing = world.resource::<ProgressionConfig>().test_commands && state.is_some();
    for (panel, wanted) in [(CLASS_PANEL, choosing), (TEST_PANEL, testing)] {
        if world.resource::<UiPanels>().is_visible(panel) != wanted {
            world
                .resource_mut::<UiPanels>()
                .set_visible(panel, wanted)
                .expect("registered");
        }
    }
}
