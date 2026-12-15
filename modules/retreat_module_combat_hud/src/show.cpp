// Putting the views on screen (port of show.rs).
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/kill_log.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/match_state.hpp"
#include "retreat_gameplay_api/roster.hpp"
#include "retreat_gameplay_api/score.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_combat_hud/view.hpp"
#include "retreat_module_combat_hud/widgets.hpp"

namespace retreat::modules_combat_hud {

namespace {

// The body of this machine's player; empty on a server.
std::optional<engine_api::Entity> local_character(engine_api::World& world) {
    const auto local = gameplay_api::local_player_id(world.resource<engine_api::NetLocalClient>(),
                                                     world.resource<gameplay_api::SoloPlayer>());
    return local ? gameplay_api::character_of(world, *local) : std::nullopt;
}

std::uint32_t ticks_for(engine_api::World& world, float seconds) {
    return std::max(gameplay_api::ticks_from_seconds(seconds, world.resource<engine_api::FixedTime>().timestep_ns()),
                    1U);
}

template <class T>
std::optional<T> copied(engine_api::World& world, std::optional<engine_api::Entity> entity) {
    const T* found = entity ? world.try_get<const T>(*entity) : nullptr;
    return found != nullptr ? std::optional<T>(*found) : std::nullopt;
}

// One widget's next line; empty hides it.
struct Line {
    std::string text;
    engine_api::HudStyle style;
};

// Changes only what differs, so the HUD is not rebuilt every frame.
void show(engine_api::UiHud& hud, std::string_view id, bool visible) {
    const engine_api::HudState* state = hud.widget(id);
    if (state != nullptr && state->visible != visible) {
        if (const auto set = hud.set_visible(id, visible); !set) {
            throw engine_api::FatalError(set.error());
        }
    }
}

void put(engine_api::UiHud& hud, std::string_view id, const std::optional<Line>& line) {
    show(hud, id, line.has_value());
    if (!line) {
        return;
    }
    const engine_api::HudState* state = hud.widget(id);
    if (state != nullptr && state->text != line->text) {
        if (const auto set = hud.set_text(id, line->text); !set) {
            throw engine_api::FatalError(set.error());
        }
    }
    if (state != nullptr && state->style != line->style) {
        if (const auto set = hud.set_style(id, line->style); !set) {
            throw engine_api::FatalError(set.error());
        }
    }
}

}  // namespace

// Starts the notice when the player's LastPickup counts up. In ticks, as the hit marker.
void time_pickup_notice(engine_api::World& world) {
    if (world.resource<engine_api::NetReplaying>().replaying) {
        return;
    }
    const auto record = copied<gameplay_api::LastPickup>(world, local_character(world));
    const std::uint32_t lifetime = ticks_for(world, world.resource<CombatHudConfig>().pickup_seconds);
    auto& notice = world.resource<PickupNotice>();
    notice.ticks_left -= notice.ticks_left > 0 ? 1U : 0U;
    if (notice.seen && record && record->count > *notice.seen) {
        notice.ticks_left = lifetime;
        notice.taken = record->items;
    }
    notice.seen = record ? std::optional(record->count) : std::nullopt;
}

// Starts the marker when the server counts a new hit. In ticks, so a script sees the same thing.
void time_hit_marker(engine_api::World& world) {
    if (world.resource<engine_api::NetReplaying>().replaying) {
        return;
    }
    std::optional<std::uint32_t> hits;
    if (const auto weapons = copied<gameplay_api::Weapons>(world, local_character(world))) {
        hits = 0;
        for (const auto& weapon : weapons->all()) {
            *hits += weapon.hits_landed;
        }
    }
    const std::uint32_t lifetime = ticks_for(world, world.resource<CombatHudConfig>().hit_marker_seconds);
    auto& marker = world.resource<HitMarker>();
    marker.ticks_left -= marker.ticks_left > 0 ? 1U : 0U;
    if (marker.seen && hits && *hits > *marker.seen) {
        marker.ticks_left = lifetime;
        marker.unshown = true;
        if (const auto& cue = world.resource<CombatHudConfig>().hit_sound) {
            world.resource<engine_api::SoundEvents>().play(
                cue->event(std::format("hud/hit/{}", *hits), std::nullopt, engine_api::EffectTime::Present));
        }
    }
    marker.seen = hits;
}

// Ages the kill feed and adds the deaths the match logged.
void time_kill_feed(engine_api::World& world) {
    if (world.resource<engine_api::NetReplaying>().replaying) {
        return;
    }
    std::optional<gameplay_api::KillLog> log;
    world.for_each_named_in_name_order<const gameplay_api::KillLog>(
        [&](engine_api::Entity entity, const gameplay_api::KillLog& found) {
            if (!log && !world.has<engine_api::RetiredEntity>(entity)) {
                log = found;
            }
        });
    const std::uint32_t lifetime = ticks_for(world, world.resource<CombatHudConfig>().kill_feed_seconds);
    world.resource<ShownKills>().feed.tick(log ? &*log : nullptr, lifetime);
}

void show_hud(engine_api::World& world) {
    const auto local = gameplay_api::local_player_id(world.resource<engine_api::NetLocalClient>(),
                                                     world.resource<gameplay_api::SoloPlayer>());
    // A server has nobody to show anything to.
    const auto playing = local_character(world);
    const engine_api::DurationNs timestep = world.resource<engine_api::FixedTime>().timestep_ns();
    std::optional<gameplay_api::MatchState> match;
    std::optional<gameplay_api::Scoreboard> board;
    if (local) {
        world.for_each_named_in_name_order<const gameplay_api::MatchState>(
            [&](engine_api::Entity entity, const gameplay_api::MatchState& state) {
                if (!match && !world.has<engine_api::RetiredEntity>(entity)) {
                    match = state;
                    board = copied<gameplay_api::Scoreboard>(world, entity);
                }
            });
    }
    const auto* actions = world.try_resource<engine_api::InputActions>();
    const bool held = actions != nullptr && actions->is_held("hud_scoreboard");
    const auto& roster = world.resource<gameplay_api::PlayerRoster>();
    const MatchView table = match_view(MatchInput{.state = match,
                                                  .board = board,
                                                  .own = local,
                                                  .scoreboard_wanted = held || world.resource<ScoreboardSwitch>().on,
                                                  .timestep_ns = timestep},
                                       roster);
    auto& marker = world.resource<HitMarker>();
    const auto& notice = world.resource<PickupNotice>();
    HudInput input;
    input.timestep_ns = timestep;
    if (playing) {
        input.health = copied<gameplay_api::Health>(world, playing);
        input.weapons = copied<gameplay_api::Weapons>(world, playing);
        input.inventory = copied<gameplay_api::Inventory>(world, playing);
        input.respawn = copied<gameplay_api::RespawnTimer>(world, playing);
        input.taken = notice.ticks_left > 0 ? notice.taken : std::vector<gameplay_api::ItemStack>{};
        input.catalog = world.resource<gameplay_api::ItemCatalog>();
        input.hit = marker.ticks_left > 0 || marker.unshown;
        input.covered = table.score_head.has_value();
    }
    const HudView view = hud_view(input);
    marker.unshown = false;

    const auto& config = world.resource<CombatHudConfig>();
    // Every text has the panel; a line about a player has the player's color.
    const engine_api::HudStyle with_panel{.color = engine_api::SrgbColor::white(), .panel = config.panel};
    const auto plain = [&with_panel](const std::optional<std::string>& text) -> std::optional<Line> {
        if (!text) {
            return std::nullopt;
        }
        return Line{.text = *text, .style = with_panel};
    };
    const auto colored = [&](const std::optional<PlayerLine>& line) -> std::optional<Line> {
        if (!line) {
            return std::nullopt;
        }
        const engine_api::SrgbColor color =
            line->player ? readable(roster.color(*line->player)) : engine_api::SrgbColor::white();
        return Line{.text = line->text, .style = {.color = color, .panel = config.panel}};
    };
    auto& hud = world.resource<engine_api::UiHud>();
    const auto& lines = world.resource<HudLines>();
    // The hit marker sits on the crosshair: no box over what is aimed at.
    put(hud, hit_widget, view.hit ? std::optional(Line{.text = config.hit_marker_text, .style = {}}) : std::nullopt);
    put(hud, health_widget, plain(view.health));
    put(hud, respawn_widget, plain(view.respawn));
    put(hud, clock_widget, plain(table.clock));
    put(hud, result_widget, colored(table.result));
    put(hud, score_head_widget, plain(table.score_head));
    for (const gameplay_api::WeaponKind kind : gameplay_api::all_weapon_kinds) {
        const auto found = std::ranges::find(view.ammo, kind, &std::pair<gameplay_api::WeaponKind, std::string>::first);
        put(hud, ammo_widget(kind), plain(found != view.ammo.end() ? std::optional(found->second) : std::nullopt));
    }
    const auto nth = [](const auto& values, std::size_t index) {
        return index < values.size() ? std::optional(values[index]) : std::nullopt;
    };
    for (std::size_t index = 0; index < lines.items.size(); ++index) {
        put(hud, lines.items[index], plain(nth(view.items, index)));
    }
    for (std::size_t index = 0; index < lines.pickups.size(); ++index) {
        put(hud, lines.pickups[index], plain(nth(view.pickups, index)));
    }
    for (std::size_t index = 0; index < lines.score_rows.size(); ++index) {
        put(hud, lines.score_rows[index], colored(nth(table.score_rows, index)));
    }
    std::vector<PlayerLine> kills;
    if (local) {
        for (const auto& entry : world.resource<ShownKills>().feed.latest(lines.kills.size())) {
            kills.push_back(kill_line(entry, roster));
        }
    }
    for (std::size_t index = 0; index < lines.kills.size(); ++index) {
        put(hud, lines.kills[index], colored(nth(kills, index)));
    }
    show(hud, crosshair_widget, view.crosshair);
}

}  // namespace retreat::modules_combat_hud
