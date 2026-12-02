//! Gates (Dungeon-Crawler GDD section 3, decided with the user 2026-12-02): portals into dungeons that
//! appear in the city, are ranked E to S, and close after their dungeon is cleared or after their
//! lifetime. They replace the fixed city portal; a game may still use static `EntryPortalSpots`.
//!
//! | Type | Written by | Read by |
//! |---|---|---|
//! | [`GateRank`] (value) | the game's data (dungeon slots) and the gates module | gates, HUD |
//! | [`EntryGate`] (component, shared, with the engine's `NetPose`) | gates (one per open gate) | entry portals (enter through it), gate looks |
//! | [`BossDefeated`] (message, `GameplaySystems::Rewards`) | monsters (a kind flagged boss died) | gates (clear the gate), extraction portals (a portal near the boss) |
//! | [`DungeonReset`] (message, written in `GameplaySystems::Act`) | gates (a gate closed: its dungeon empties) | monsters, dungeon chests, extraction portals, corpse loot (read in `Drops` or later) |
//!
//! **Fixed dungeon slots** (decided with the user 2026-12-02): every dungeon a gate can lead to is an
//! area of the map, prepared in advance (one per slot, each with a rank). A gate takes a free slot;
//! when it closes, its area is reset ([`DungeonReset`]) for the next gate.

use bevy::prelude::*;
use retreat_engine_api::NetState;
use serde::{Deserialize, Serialize};

use crate::AreaId;

/// A gate's rank, from very easy (E) to catastrophic (S). The rank of the dungeon a gate leads to
/// sets its monsters' strength (the area's tier is `index() + 1`).
#[derive(
    Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Hash, Default, Serialize, Deserialize,
)]
pub enum GateRank {
    #[default]
    E,
    D,
    C,
    B,
    A,
    S,
}

impl GateRank {
    /// Every rank, weakest first.
    pub const ALL: [GateRank; 6] = [
        GateRank::E,
        GateRank::D,
        GateRank::C,
        GateRank::B,
        GateRank::A,
        GateRank::S,
    ];

    /// 0 for E up to 5 for S.
    pub fn index(self) -> usize {
        Self::ALL
            .iter()
            .position(|rank| *rank == self)
            .expect("every rank is in ALL")
    }

    /// The letter players see (`"E"`).
    pub fn letter(self) -> &'static str {
        match self {
            GateRank::E => "E",
            GateRank::D => "D",
            GateRank::C => "C",
            GateRank::B => "B",
            GateRank::A => "A",
            GateRank::S => "S",
        }
    }

    /// The rank written as its letter (either case), or `None`.
    pub fn parse(text: &str) -> Option<GateRank> {
        Self::ALL
            .into_iter()
            .find(|rank| rank.letter().eq_ignore_ascii_case(text))
    }

    /// The rank one weaker (`None` for E).
    pub fn weaker(self) -> Option<GateRank> {
        self.index().checked_sub(1).map(|index| Self::ALL[index])
    }
}

/// An open gate (shared, on an entity `gate_<n>` with the engine's `NetPose` at its feet): the
/// dungeon area it leads to, the rank players see (not always the true one: the true rank is the
/// server's secret), how near a character's feet must be to use it, and whether its boss is
/// defeated.
#[derive(Component, Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct EntryGate {
    pub dungeon: AreaId,
    pub shown_rank: GateRank,
    pub reach: f32,
    pub cleared: bool,
}

impl NetState for EntryGate {
    const ID: &'static str = "gameplay.entry_gate";
}

/// "A boss died": the area it died in and where its feet were. Written by the monsters module in
/// `GameplaySystems::Rewards`, read in `GameplaySystems::Drops`.
#[derive(Message, Debug, Clone, PartialEq)]
pub struct BossDefeated {
    pub area: AreaId,
    pub feet: Vec3,
}

/// "This dungeon area starts over": its gate closed and everyone was sent out. Every module that
/// keeps state in a dungeon puts it back as new (monsters alive again, chests refilled, drops,
/// portals and corpses gone). Written in `GameplaySystems::Act`, read in `Drops` or later.
#[derive(Message, Debug, Clone, PartialEq, Eq)]
pub struct DungeonReset {
    pub area: AreaId,
}

/// The dungeon areas a gate can lead to that have no open gate now (decided 2026-12-02: nobody can
/// reach them, so nothing lives there; 84 idle monsters in twelve empty dungeons cost the server
/// most of its tick). Kept by the gates module (`GameplaySystems::Drops`); the monsters module
/// spawns nothing in them. Empty in a game without gates: every area is open.
#[derive(Resource, Debug, Clone, Default, PartialEq, Eq)]
pub struct ClosedDungeons(pub std::collections::BTreeSet<AreaId>);

impl ClosedDungeons {
    /// Whether `area` is a dungeon with no gate open.
    pub fn is_closed(&self, area: &AreaId) -> bool {
        self.0.contains(area)
    }
}

#[cfg(test)]
mod tests {
    use super::GateRank;

    #[test]
    fn ranks_go_from_e_to_s_and_parse_their_letters() {
        let letters: Vec<&str> = GateRank::ALL.iter().map(|rank| rank.letter()).collect();
        assert_eq!(letters, ["E", "D", "C", "B", "A", "S"]);
        for (index, rank) in GateRank::ALL.into_iter().enumerate() {
            assert_eq!(rank.index(), index);
            assert_eq!(GateRank::parse(rank.letter()), Some(rank));
        }
        assert_eq!(GateRank::parse("c"), Some(GateRank::C));
        assert_eq!(GateRank::parse("X"), None);
    }

    #[test]
    fn only_e_has_no_weaker_rank() {
        assert_eq!(GateRank::E.weaker(), None);
        assert_eq!(GateRank::D.weaker(), Some(GateRank::E));
        assert_eq!(GateRank::S.weaker(), Some(GateRank::A));
    }
}
