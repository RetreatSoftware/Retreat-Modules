# Reference output of the frozen Rust gameplay modules

Captured from Retreat-Modules commit `87dd910` (task G of `Retreat/CPP_MIGRATION_TASKS.md`). A C++ port
replays each case's inputs and must produce the same outputs. Data (catalogs, tables, configs) is test data
written into the files, not the games' real data. Do not regenerate or edit these by hand.

## How they were produced

`dump_source/*.rs.txt` is the program (renamed so nothing compiles it). It ran in a throwaway workspace
outside the repositories: a copy of `crates/`, `Cargo.toml` and `Cargo.lock`, plus a `dump` member
(`dump_source/Cargo.toml.txt`). In the copy only, visibility was widened so real private functions could be
called: in `retreat_module_gates` and `retreat_module_extraction_portals`, `mod` and `pub(crate)` became
`pub`, and `open_by_chance`, `spots_by_area`, `open_portal`, `open_portal_for` and `PortalClock` were made
public, and `mod combo` in `retreat_module_melee` became `pub mod combo`. No logic changed.

    cargo run -p dump -- <Retreat-Modules>/migration/reference <Retreat-Modules>

Two runs gave byte-identical files.

## Reading the numbers

- Random draws: `Dice::below(n)` is `SimulationRng::next_u64() % n` (the generator itself is CoreSDK's
  `retreat_rng`, with its own goldens). Seeds are `SimulationRng::from_seed(seed)`; monster drops use
  `SimulationSeed(seed).stream("monsters.drop", "<spot>/<life>")`.
- Floats are the shortest decimal that round-trips to the same f32. `[value, "0x........"]` adds the bits.
- The simulation tick is 15625 microseconds (64 Hz).
- Trigonometry (view directions, aim angles, guard arcs, special lines and boxes) used the Windows C
  library through `bevy::math::ops`; `glam` had `libm` and `scalar-math` on, as in the games' builds. The
  C++ port uses its own `sin`/`cos`/`atan2`, so compare those values within a few ULP and expect no
  difference in the booleans except exactly on a boundary. Integer results must match exactly.
- 64-bit hashes and uids are decimal strings.

## Files

| File | Proves | C++ task |
|---|---|---|
| `item_rolls.json` | rarity weights, `between`, `roll_item`, `roll_random`, the `items.grant_test` draw order | M1, MB1 |
| `loot.json` | loot tables, gold stacks, shared-RNG chest fills, per-monster drop streams | M1, MB4, MB5 |
| `progression.json` | XP curve, `gain_xp`, `derive_stats`, gear stats, ability unlocks and cooldowns, XP split, tier strength | M1, MB3, MB4 |
| `vitals.json` | stamina and mana pools in thousandths, regeneration | M1, MB3 |
| `combat.json` | `can_harm`, guard, health, damage scaling, aim, spawn choice, channel interruption, rocket blast | M1, MB3, MA1..MA4 |
| `timing.json` | seconds to ticks, attack and ability hit delays, pending hits, melee combo steps | M1, MB3 |
| `arena_rules.json` | weapon fire/reload, stack inventory, scoreboard, match rewards | M1, MA1..MA4 |
| `grid_inventory.json` | free spot search, fits, stack adds, window arranging, move and equip rules | M1, MB1, MB2 |
| `economy.json` | listing fee, payment split, taking gold, vendor prices, trade book and offer hash, saved container, listing and balance JSON | M1, MB1, MB2, MB7, MB8 |
| `selection.json` | seeded gate spawns (slot, spot, misjudged rank) and extraction portal openings | MB5 |
| `monsters.json` | the `decide` brain rule, special choice, cooldown hash, marked spots, hit and shockwave shapes | MB4 |
| `modules.json` | every module manifest and resolver plan (Arena, Dungeon-Crawler, each module alone, error texts) | M2 |
| `records_account/` | account, character and world records written by the Rust build (copied from Dungeon-Crawler `migration/reference/records/expedition/`): the C++ account module reads them | MB2 |

The MB task numbers follow the module order in the task table (about four per task); the orchestrator's
split decides the exact task.

`record_text` fields are the exact JSON text the Rust build serializes (`serde_json`, keys sorted).

## Not captured here, and why

- Anything that needs a running app with physics, navigation or networking: projectile and swing hit
  detection (shape casts), monster movement and paths, lag compensation, `aim_from_view`, melee/ranged/
  ability command flows, entry/extraction channels, death and corpse flow, party and chat delivery. These
  are covered by each module's tests and the `.cmds` scripts (and their `state.hash` goldens).
- Atomic item transactions and record concurrency (`apply_item_transaction`, `buy_into_bag`,
  `deliver_to_town_chest`, wallet deposit/withdraw): world and record-store behaviour, covered by tests.
- Presentation rules (HUD lines, tooltips, animation choice, camera placement, music mood, sounds, special
  effect pieces such as cracks, rocks and crystals): not in the "numbers must not move" scope.
- The games' real data tables (Dungeon-Crawler placeholder items, combat and economy) live in the games;
  their goldens belong to the game captures.
- `abilities` effect application and cast refusals need a world; their numbers come from `timing.json`,
  `progression.json` (cooldowns, power) and `combat.json` (`scaled_damage`).
