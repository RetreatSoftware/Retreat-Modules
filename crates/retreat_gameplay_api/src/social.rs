//! Parties (crawler plan, phase 5; decided with the user: members cannot hurt each other and see
//! each other on the minimap).
//!
//! The `party` module puts [`PartyMember`] on every body whose character is in a party (shared, so
//! every machine judges harm the same way) and takes it away when the character leaves. Who may
//! hurt whom stays the contract's [`crate::can_harm`], told whether both are in one party
//! ([`same_party`]). The minimap shows the members through `MarkerKind::PartyMember` marks.

use bevy::prelude::*;
use retreat_engine_api::NetState;
use serde::{Deserialize, Serialize};

/// The party a body's character belongs to (shared; absent: in no party).
#[derive(Component, Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct PartyMember {
    pub party: u32,
}

impl NetState for PartyMember {
    const ID: &'static str = "gameplay.party_member";
}

/// Whether two bodies' party memberships put them in one party. Pure.
pub fn same_party(a: Option<PartyMember>, b: Option<PartyMember>) -> bool {
    matches!((a, b), (Some(a), Some(b)) if a.party == b.party)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_members_of_one_party_are_in_the_same_party() {
        let one = Some(PartyMember { party: 1 });
        let two = Some(PartyMember { party: 2 });
        assert!(same_party(one, one));
        assert!(!same_party(one, two));
        assert!(!same_party(one, None));
        assert!(!same_party(None, None));
    }
}
