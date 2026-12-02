//! Which maps `arena.load` can build: the module's own `graybox` plus every map a game adds.
//!
//! A map only one game uses is that game's data (decided with the user 2026-12-02, module granularity
//! audit): the game writes a function returning [`ArenaMap`] and adds it with
//! [`ArenaMapsExt::add_arena_map`], before or after adding the plugin.

use crate::graybox_map::graybox_map;
use crate::map::ArenaMap;
use bevy::prelude::*;

/// Builds one map.
pub type MapBuilder = fn() -> ArenaMap;

/// Every loadable map: its id and the function that builds it, in the order they were added.
#[derive(Resource, Clone)]
pub struct ArenaMaps(pub Vec<(String, MapBuilder)>);

impl Default for ArenaMaps {
    /// The module's own map: `graybox` (the arena).
    fn default() -> Self {
        Self(vec![("graybox".to_string(), graybox_map as MapBuilder)])
    }
}

impl ArenaMaps {
    /// The builder of map `id`, if it was added.
    pub fn get(&self, id: &str) -> Option<MapBuilder> {
        self.0
            .iter()
            .find(|(name, _)| name == id)
            .map(|(_, build)| *build)
    }

    /// Every map id, in the order they were added.
    pub fn ids(&self) -> Vec<&str> {
        self.0.iter().map(|(name, _)| name.as_str()).collect()
    }
}

/// Adds a game's map to `arena.load`.
pub trait ArenaMapsExt {
    /// Makes `arena.load <id>` build the map from `build`. Panics when `id` is already taken, because
    /// two maps with one id would make the loaded map depend on the order plugins were added.
    fn add_arena_map(&mut self, id: &str, build: MapBuilder) -> &mut Self;
}

impl ArenaMapsExt for App {
    fn add_arena_map(&mut self, id: &str, build: MapBuilder) -> &mut Self {
        let mut maps = self.world_mut().get_resource_or_init::<ArenaMaps>();
        assert!(
            maps.get(id).is_none(),
            "arena: map id `{id}` is already taken (maps: {}); give the game's map another id",
            maps.ids().join(", ")
        );
        maps.0.push((id.to_string(), build));
        self
    }
}
