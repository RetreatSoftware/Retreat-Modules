// Highscore module: `score.add <points>`, `score.reset`, `score.save`, `score.load`, `score.show`. The score is a
// versioned document saved through the engine's SaveStore; older saves are migrated (`migrate`).
#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_store/json_text.hpp"

namespace retreat::modules_highscore {

// The id this module saves under.
inline constexpr std::string_view highscore_module_id = "highscore";
// The data version this module writes and the newest it can read.
inline constexpr std::uint32_t data_version = 2;
// Most points one `score.add` may give (a typo like `score.add 99999999999` stays harmless).
inline constexpr std::uint32_t max_points_per_add = 1'000'000;

// The current and best score (a resource).
struct Score {
    std::uint64_t current = 0;
    std::uint64_t best = 0;
    [[nodiscard]] bool operator==(const Score&) const = default;
};

// The saved data of a score, at `data_version`.
[[nodiscard]] engine_store::Json score_to_data(const Score& score);

// Saved data of any version up to `data_version` as a score; the error says what is wrong.
[[nodiscard]] std::expected<Score, std::string> migrate(std::uint32_t version, const engine_store::Json& data);

void install_highscore(engine_api::App& app);

}  // namespace retreat::modules_highscore
