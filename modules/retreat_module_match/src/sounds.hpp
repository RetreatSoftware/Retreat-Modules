// What this machine saw of the match last tick. Local to the machine: not rolled back.
#pragma once

#include <cstdint>
#include <optional>

namespace retreat::modules_match {

struct SeenMatch {
    std::uint32_t number = 0;
    bool finished = false;
    [[nodiscard]] bool operator==(const SeenMatch&) const = default;
};

struct MatchSoundMemory {
    std::optional<SeenMatch> seen;
};

}  // namespace retreat::modules_match
