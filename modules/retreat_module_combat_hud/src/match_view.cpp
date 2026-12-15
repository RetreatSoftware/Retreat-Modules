#include "retreat_module_combat_hud/match_view.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <string_view>

namespace retreat::modules_combat_hud {

namespace {

// Columns of fixed width: the HUD's font has one width for every character.
std::string score_line(std::string_view mark, std::string_view name, std::string_view points, std::string_view kills,
                       std::string_view deaths) {
    return std::format("{:<2}{:<9.9}{:>4}{:>4}{:>4}", mark, name, points, kills, deaths);
}

}  // namespace

MatchView match_view(const MatchInput& input, const gameplay_api::PlayerRoster& roster) {
    // Whole seconds, rounded up: "1" until the moment itself.
    const auto seconds = [&input](std::uint32_t ticks) {
        const double step = static_cast<double>(input.timestep_ns) / 1.0e9;
        return static_cast<std::uint64_t>(std::max(std::ceil(step * static_cast<double>(ticks)), 1.0));
    };
    MatchView view;
    bool finished = false;
    if (input.state) {
        const gameplay_api::MatchPhase& phase = input.state->phase;
        if (phase.kind == gameplay_api::MatchPhase::Kind::Running) {
            const std::uint64_t left = seconds(phase.ticks_left);
            view.clock = std::format("{}:{:02}", left / 60, left % 60);
        } else {
            finished = true;
            view.clock = std::format("Next match in {}", seconds(phase.ticks_until_restart));
            view.result = PlayerLine{
                .player = phase.winner,
                .text = phase.winner ? std::format("{} wins", roster.name(*phase.winner)) : std::string("Draw")};
        }
    }
    if (input.board && (finished || input.scoreboard_wanted)) {
        view.score_head = score_line("", "Player", "Pts", "K", "D");
        for (const auto& line : input.board->standings()) {
            const std::string_view mark = input.own == line.player ? ">" : "";
            view.score_rows.push_back(
                PlayerLine{.player = line.player,
                           .text = score_line(mark, roster.name(line.player), std::to_string(line.points),
                                              std::to_string(line.kills), std::to_string(line.deaths))});
        }
    }
    return view;
}

PlayerLine kill_line(const gameplay_api::KillEntry& entry, const gameplay_api::PlayerRoster& roster) {
    const std::string& victim = roster.name(entry.victim);
    std::string text;
    if (entry.killer && *entry.killer != entry.victim) {
        text = std::format("{} killed {}", roster.name(*entry.killer), victim);
    } else if (entry.killer) {
        text = std::format("{} blew up", victim);
    } else {
        text = std::format("{} fell", victim);
    }
    return PlayerLine{.player = entry.killer.value_or(entry.victim), .text = std::move(text)};
}

void KillFeed::tick(const gameplay_api::KillLog* log, std::uint32_t lifetime) {
    for (Shown& shown : shown_) {
        shown.ticks_left -= shown.ticks_left > 0 ? 1U : 0U;
    }
    std::erase_if(shown_, [](const Shown& shown) { return shown.ticks_left == 0; });
    if (log == nullptr) {
        seen_.reset();
        shown_.clear();
        return;
    }
    const std::uint32_t next = log->next_number();
    // A correction can take back a predicted death.
    std::erase_if(shown_, [next](const Shown& shown) { return shown.entry.number >= next; });
    if (seen_) {
        for (const auto& entry : log->entries()) {
            if (entry.number >= *seen_) {
                shown_.push_back(Shown{.entry = entry, .ticks_left = lifetime});
            }
        }
    }
    seen_ = next;
}

std::vector<gameplay_api::KillEntry> KillFeed::latest(std::size_t most) const {
    std::vector<gameplay_api::KillEntry> entries;
    for (std::size_t index = shown_.size() > most ? shown_.size() - most : 0; index < shown_.size(); ++index) {
        entries.push_back(shown_[index].entry);
    }
    return entries;
}

}  // namespace retreat::modules_combat_hud
