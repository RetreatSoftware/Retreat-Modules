//! Trade requests and open trades as plain data, with the trade rules as pure methods (tested in
//! `tests/direct_trade`). Only the machine that decides the game keeps a [`TradeBook`].

use bevy::prelude::*;
use retreat_gameplay_api::CharacterId;

/// A trade request not yet answered.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct TradeRequest {
    pub from: CharacterId,
    pub to: CharacterId,
    pub ticks_left: u32,
}

/// What a side of a trade offers, as last seen: (item uid, quantity) of each offered item.
pub type OfferSeen = Vec<(u64, u32)>;

/// An open trade between `a` (who asked) and `b`.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Trade {
    pub a: CharacterId,
    pub b: CharacterId,
    pub a_confirmed: bool,
    pub b_confirmed: bool,
    pub a_offer: OfferSeen,
    pub b_offer: OfferSeen,
}

impl Trade {
    /// The other side of `character` (`None`: not in this trade).
    pub fn partner_of(&self, character: &CharacterId) -> Option<&CharacterId> {
        if self.a == *character {
            Some(&self.b)
        } else if self.b == *character {
            Some(&self.a)
        } else {
            None
        }
    }

    /// Whether `character` confirmed.
    pub fn confirmed(&self, character: &CharacterId) -> bool {
        if self.a == *character {
            self.a_confirmed
        } else {
            self.b == *character && self.b_confirmed
        }
    }

    /// Whether both sides confirmed.
    pub fn both_confirmed(&self) -> bool {
        self.a_confirmed && self.b_confirmed
    }
}

/// Every request and open trade (a server-only resource, not simulation state).
#[derive(Resource, Debug, Clone, Default, PartialEq, Eq)]
pub struct TradeBook {
    pub requests: Vec<TradeRequest>,
    pub trades: Vec<Trade>,
}

impl TradeBook {
    /// The trade `character` is in.
    pub fn trade_of(&self, character: &CharacterId) -> Option<&Trade> {
        self.trades
            .iter()
            .find(|trade| trade.partner_of(character).is_some())
    }

    fn trade_of_mut(&mut self, character: &CharacterId) -> Option<&mut Trade> {
        self.trades
            .iter_mut()
            .find(|trade| trade.partner_of(character).is_some())
    }

    /// The request waiting for `character`'s answer.
    pub fn request_for(&self, character: &CharacterId) -> Option<&TradeRequest> {
        self.requests
            .iter()
            .find(|request| request.to == *character)
    }

    /// `from` asks `to` to trade (a newer request to `to` replaces an older one).
    pub fn request(
        &mut self,
        from: &CharacterId,
        to: &CharacterId,
        ticks: u32,
    ) -> Result<(), String> {
        if from == to {
            return Err("you cannot trade with yourself".to_string());
        }
        if self.trade_of(from).is_some() {
            return Err("you are already trading".to_string());
        }
        if self.trade_of(to).is_some() {
            return Err("they are already trading".to_string());
        }
        self.requests.retain(|request| request.to != *to);
        self.requests.push(TradeRequest {
            from: from.clone(),
            to: to.clone(),
            ticks_left: ticks,
        });
        Ok(())
    }

    /// `character` accepts its request: the trade opens.
    pub fn accept(&mut self, character: &CharacterId) -> Result<(), String> {
        let request = self
            .request_for(character)
            .cloned()
            .ok_or("nobody asked you to trade")?;
        self.requests.retain(|found| found.to != *character);
        if self.trade_of(&request.from).is_some() {
            return Err("they are already trading".to_string());
        }
        if self.trade_of(character).is_some() {
            return Err("you are already trading".to_string());
        }
        self.requests
            .retain(|found| found.from != *character && found.from != request.from);
        self.trades.push(Trade {
            a: request.from,
            b: character.clone(),
            a_confirmed: false,
            b_confirmed: false,
            a_offer: Vec::new(),
            b_offer: Vec::new(),
        });
        Ok(())
    }

    /// `character` declines its request.
    pub fn decline(&mut self, character: &CharacterId) -> Result<(), String> {
        if self.request_for(character).is_none() {
            return Err("nobody asked you to trade".to_string());
        }
        self.requests.retain(|request| request.to != *character);
        Ok(())
    }

    /// `character` ends its trade; returns the partner.
    pub fn cancel(&mut self, character: &CharacterId) -> Result<CharacterId, String> {
        let index = self
            .trades
            .iter()
            .position(|trade| trade.partner_of(character).is_some())
            .ok_or("you are not trading")?;
        let trade = self.trades.remove(index);
        Ok(trade
            .partner_of(character)
            .cloned()
            .expect("found by partner_of"))
    }

    /// `character` confirms the offers as they are.
    pub fn confirm(&mut self, character: &CharacterId) -> Result<(), String> {
        let trade = self.trade_of_mut(character).ok_or("you are not trading")?;
        if trade.a == *character {
            trade.a_confirmed = true;
        } else {
            trade.b_confirmed = true;
        }
        Ok(())
    }

    /// The offers of `character`'s trade are now `mine` and `theirs`: any change takes both
    /// confirmations back (nobody agrees to an offer they did not see).
    pub fn see_offers(&mut self, character: &CharacterId, mine: OfferSeen, theirs: OfferSeen) {
        let Some(trade) = self.trade_of_mut(character) else {
            return;
        };
        let (a, b) = if trade.a == *character {
            (mine, theirs)
        } else {
            (theirs, mine)
        };
        if trade.a_offer != a || trade.b_offer != b {
            trade.a_offer = a;
            trade.b_offer = b;
            trade.a_confirmed = false;
            trade.b_confirmed = false;
        }
    }

    /// Takes both confirmations of `character`'s trade back (a swap that did not fit).
    pub fn unconfirm(&mut self, character: &CharacterId) {
        if let Some(trade) = self.trade_of_mut(character) {
            trade.a_confirmed = false;
            trade.b_confirmed = false;
        }
    }

    /// One tick: requests count down and expire.
    pub fn tick(&mut self) {
        for request in &mut self.requests {
            request.ticks_left = request.ticks_left.saturating_sub(1);
        }
        self.requests.retain(|request| request.ticks_left > 0);
    }

    /// Trades and requests of characters not in `allowed` end (they stopped playing or left the
    /// city). Returns the characters whose trade ended.
    pub fn keep_only(&mut self, allowed: &[CharacterId]) -> Vec<CharacterId> {
        let mut ended = Vec::new();
        self.trades.retain(|trade| {
            let keep = allowed.contains(&trade.a) && allowed.contains(&trade.b);
            if !keep {
                ended.push(trade.a.clone());
                ended.push(trade.b.clone());
            }
            keep
        });
        self.requests
            .retain(|request| allowed.contains(&request.from) && allowed.contains(&request.to));
        ended
    }
}
