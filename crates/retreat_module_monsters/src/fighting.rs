//! Marks the monsters that are fighting with the contract's `Fighting` (every machine, from the
//! shared [`Monster`] state).

use bevy::prelude::*;
use retreat_engine_api::{NetReplaying, RetiredEntity};
use retreat_gameplay_api::{Fighting, Health};

use crate::brain::Mode;
use crate::{Monster, MonstersConfig};

/// Whether a living monster in `mode` is fighting: anything but resting or walking home. Pure.
pub fn is_fighting(mode: Mode) -> bool {
    !matches!(mode, Mode::Idle | Mode::Return)
}

type Marked<'w, 's> = Query<
    'w,
    's,
    (
        Entity,
        &'static Monster,
        Option<&'static Health>,
        Option<&'static Fighting>,
        Has<RetiredEntity>,
    ),
>;

pub(crate) fn mark_fighting_monsters(
    monsters: Marked,
    config: Res<MonstersConfig>,
    replaying: Res<NetReplaying>,
    mut commands: Commands,
) {
    if replaying.0 {
        return;
    }
    for (entity, monster, health, marked, retired) in &monsters {
        let alive = health.is_none_or(Health::is_alive);
        let wanted = (alive && !retired && is_fighting(monster.mode))
            .then(|| config.kind(&monster.kind))
            .flatten()
            .map(|kind| Fighting {
                boss_music: kind.boss_music,
            });
        match (wanted, marked) {
            (Some(wanted), marked) if marked != Some(&wanted) => {
                commands.entity(entity).insert(wanted);
            }
            (None, Some(_)) => {
                commands.entity(entity).remove::<Fighting>();
            }
            _ => {}
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn resting_and_walking_home_are_not_fighting() {
        assert!(!is_fighting(Mode::Idle));
        assert!(!is_fighting(Mode::Return));
        for mode in [Mode::Notice, Mode::Chase, Mode::Windup, Mode::Recover] {
            assert!(is_fighting(mode), "{mode:?}");
        }
    }
}
