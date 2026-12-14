// Rolling item instances (port of `item_roll.rs`): pure, from one random source. Used by `item_rolls` and by loot.
#pragma once

#include <cstdint>
#include <optional>
#include <span>

#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_gameplay_api/grid_item.hpp"

namespace retreat::gameplay_api {

// A random source.
class Dice {
public:
    Dice() = default;
    Dice(const Dice&) = default;
    Dice& operator=(const Dice&) = default;
    Dice(Dice&&) = default;
    Dice& operator=(Dice&&) = default;
    virtual ~Dice() = default;

    // A number in `0..n` (`n > 0`).
    virtual std::uint64_t below(std::uint64_t n) = 0;
};

// SimulationRng as Dice: every roll that changes the game draws from it.
class SimulationDice final : public Dice {
public:
    explicit SimulationDice(engine_api::SimulationRng& rng) : rng_(&rng) {}

    std::uint64_t below(std::uint64_t n) override {
        return rng_->rng.next_u64() % n;
    }

private:
    // Points into the caller's resource; a SimulationDice is a local of one call.
    engine_api::SimulationRng* rng_;
};

// A number in `min..=max`.
[[nodiscard]] std::int64_t between(Dice& dice, std::int64_t min, std::int64_t max);

// Picks a rarity by weight; nullptr when every weight is 0. Points into `rarities`.
[[nodiscard]] const ItemRarity* pick_rarity(std::span<const ItemRarity> rarities, Dice& dice);

// Rolls an item of `base` and `rarity` at `item_level` (at least 1): as many different affixes from the base's pool as
// the rarity allows (fewer when the pool is smaller), each value in the affix's range moved up by `per_level` for every
// level above 1. The level requirement is the item level. The uid is left 0 for the caller.
[[nodiscard]] GridItem roll_item(const GridItemCatalog& catalog, const ItemBase& base, const ItemRarity& rarity,
                                 std::uint32_t item_level, Dice& dice);

// Rolls a random rollable base at a random rarity.
[[nodiscard]] std::optional<GridItem> roll_random(const GridItemCatalog& catalog, std::uint32_t item_level, Dice& dice);

}  // namespace retreat::gameplay_api
