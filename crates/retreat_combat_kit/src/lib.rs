//! What every crawler combat module (`melee`, `ranged`, `abilities`, `monsters`) does the same way.
//! A library, not a module: it registers nothing and owns no state. It gives:
//! - [`who`]: this machine's body, who is alive, who may hurt whom (factions and area rules);
//! - [`aim`]: aiming at what the center of the screen shows, and the lag-compensation view tick;
//! - [`strike`]: a swing that hurts what its arc touches;
//! - [`flight`]: one tick of the contract's projectiles;
//! - [`readout`]: the bottom-left HUD lines of the crawler modules;
//! - [`press`]: a held button that acts on its press, without the click that took the cursor.

pub mod aim;
pub mod flight;
pub mod press;
pub mod readout;
pub mod strike;
pub mod who;

pub use aim::{aim_angles, aim_from_view, view_tick_for};
pub use flight::{PROJECTILE_LINGER_TICKS, fly_projectiles};
pub use press::PressMemory;
pub use readout::{READOUT_PANEL, set_readout};
pub use strike::{Swing, swing_hits};
pub use who::{
    area_rules_at, dead_combatants, is_alive, is_hit_stunned, local_body, may_harm, named, power_of,
};
