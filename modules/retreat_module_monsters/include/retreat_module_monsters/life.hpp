// What a kill's rewards are made of (Rust `life.rs`), public so tests can state the rules.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace retreat::modules_monsters {

// The derived random stream a kill's drop rolls from (engine SimulationSeed::stream), keyed by `drop_stream_key`.
inline constexpr const char* drop_stream = "monsters.drop";
// `<spot>/<life>`: the same on every machine.
[[nodiscard]] std::string drop_stream_key(const std::string& spot, std::uint32_t life);
// Splits `xp` among `dealt` by damage: shares rounded down, what rounding leaves to the top dealer (ties: first name).
[[nodiscard]] std::vector<std::pair<std::string, std::uint32_t>> split_xp(std::uint32_t xp,
                                                                         const std::map<std::string, std::uint32_t>& dealt);

}  // namespace retreat::modules_monsters
