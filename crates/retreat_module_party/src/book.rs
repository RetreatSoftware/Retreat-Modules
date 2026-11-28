//! The parties of a server as plain data, with the party rules as pure methods (tested in
//! `tests/party`). Only the machine that decides the game keeps a [`PartyBook`].

use bevy::prelude::*;
use retreat_gameplay_api::CharacterId;

/// One party: its id, its leader and its members in the order they joined (the leader among them).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Party {
    pub id: u32,
    pub leader: CharacterId,
    pub members: Vec<CharacterId>,
}

/// An invitation not yet answered.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Invite {
    pub inviter: CharacterId,
    pub invitee: CharacterId,
    pub ticks_left: u32,
}

/// Every party and invitation (a server-only resource, not simulation state: clients see their
/// own party through `PartyView`).
#[derive(Resource, Debug, Clone, Default, PartialEq, Eq)]
pub struct PartyBook {
    pub next_id: u32,
    pub parties: Vec<Party>,
    pub invites: Vec<Invite>,
}

impl PartyBook {
    /// The party `character` is in.
    pub fn party_of(&self, character: &CharacterId) -> Option<&Party> {
        self.parties
            .iter()
            .find(|party| party.members.contains(character))
    }

    /// The invitation waiting for `invitee`.
    pub fn invite_for(&self, invitee: &CharacterId) -> Option<&Invite> {
        self.invites
            .iter()
            .find(|invite| invite.invitee == *invitee)
    }

    /// `inviter` invites `invitee` (a newer invitation replaces an older one for the same
    /// invitee). Only a party's leader invites (a character in no party may invite: the party is
    /// made when the invitation is accepted); a full party, a member and oneself cannot be invited.
    pub fn invite(
        &mut self,
        inviter: &CharacterId,
        invitee: &CharacterId,
        max_size: usize,
        ticks: u32,
    ) -> Result<(), String> {
        if inviter == invitee {
            return Err("you cannot invite yourself".to_string());
        }
        if let Some(party) = self.party_of(inviter) {
            if party.leader != *inviter {
                return Err("only the party's leader invites".to_string());
            }
            if party.members.len() >= max_size {
                return Err(format!("the party is full ({max_size})"));
            }
        }
        if self.party_of(invitee).is_some() {
            return Err("they are already in a party".to_string());
        }
        self.invites.retain(|invite| invite.invitee != *invitee);
        self.invites.push(Invite {
            inviter: inviter.clone(),
            invitee: invitee.clone(),
            ticks_left: ticks,
        });
        Ok(())
    }

    /// `invitee` accepts its invitation: it joins the inviter's party, made now with the inviter as
    /// leader when the inviter has none. Returns the party id.
    pub fn accept(&mut self, invitee: &CharacterId, max_size: usize) -> Result<u32, String> {
        let invite = self
            .invite_for(invitee)
            .cloned()
            .ok_or("you have no invitation")?;
        self.invites.retain(|found| found.invitee != *invitee);
        if self.party_of(invitee).is_some() {
            return Err("you are already in a party".to_string());
        }
        let id = match self.party_of(&invite.inviter) {
            Some(party) if party.leader != invite.inviter => {
                return Err("the invitation is no longer valid".to_string());
            }
            Some(party) if party.members.len() >= max_size => {
                return Err(format!("the party is full ({max_size})"));
            }
            Some(party) => party.id,
            None => {
                self.next_id += 1;
                self.parties.push(Party {
                    id: self.next_id,
                    leader: invite.inviter.clone(),
                    members: vec![invite.inviter.clone()],
                });
                self.next_id
            }
        };
        let party = self
            .parties
            .iter_mut()
            .find(|party| party.id == id)
            .expect("found or made above");
        party.members.push(invitee.clone());
        Ok(id)
    }

    /// `invitee` declines its invitation.
    pub fn decline(&mut self, invitee: &CharacterId) -> Result<(), String> {
        if self.invite_for(invitee).is_none() {
            return Err("you have no invitation".to_string());
        }
        self.invites.retain(|invite| invite.invitee != *invitee);
        Ok(())
    }

    /// `member` leaves its party. A leader who leaves hands the lead to the member who joined
    /// next; a party left with one member ends.
    pub fn leave(&mut self, member: &CharacterId) -> Result<(), String> {
        let index = self
            .parties
            .iter()
            .position(|party| party.members.contains(member))
            .ok_or("you are not in a party")?;
        let party = &mut self.parties[index];
        party.members.retain(|found| found != member);
        if party.leader == *member
            && let Some(next) = party.members.first()
        {
            party.leader = next.clone();
        }
        if party.members.len() <= 1 {
            // The last member's own invitations stay (it may still form a new party).
            self.parties.remove(index);
        }
        Ok(())
    }

    /// The leader `leader` removes `member` from its party.
    pub fn kick(&mut self, leader: &CharacterId, member: &CharacterId) -> Result<(), String> {
        let party = self.party_of(leader).ok_or("you are not in a party")?;
        if party.leader != *leader {
            return Err("only the party's leader removes members".to_string());
        }
        if leader == member {
            return Err("leave the party instead".to_string());
        }
        if !party.members.contains(member) {
            return Err("they are not in your party".to_string());
        }
        self.leave(member)
    }

    /// One tick: invitations count down and expire.
    pub fn tick(&mut self) {
        for invite in &mut self.invites {
            invite.ticks_left = invite.ticks_left.saturating_sub(1);
        }
        self.invites.retain(|invite| invite.ticks_left > 0);
    }

    /// Characters that no longer play leave their party, and their invitations go (a logout
    /// leaves the party: the session's default, asked of the user).
    pub fn keep_only(&mut self, playing: &[CharacterId]) {
        let gone: Vec<CharacterId> = self
            .parties
            .iter()
            .flat_map(|party| party.members.iter())
            .filter(|member| !playing.contains(member))
            .cloned()
            .collect();
        for member in gone {
            let _ = self.leave(&member);
        }
        self.invites.retain(|invite| {
            playing.contains(&invite.inviter) && playing.contains(&invite.invitee)
        });
    }
}
