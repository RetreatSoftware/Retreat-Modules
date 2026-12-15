// Every frame: this machine's character's HUD (port of `show_hud`).
#include "show.hpp"

#include <algorithm>
#include <format>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>

#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/ui_grid.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/interaction.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/progression.hpp"
#include "retreat_module_crawler_hud/config.hpp"
#include "retreat_module_crawler_hud/module.hpp"

namespace retreat::modules_crawler_hud {

namespace {

using engine_api::HudStyle;
using engine_api::SrgbColor;

// One line of the HUD: hidden for nullopt, else its text, fill (bars) and colors.
struct Line {
    std::string text;
    std::optional<float> fill;
    HudStyle style;
};

void show(engine_api::UiHud& hud, std::string_view id, const std::optional<Line>& line) {
    const engine_api::HudState* state = hud.widget(id);
    if (state == nullptr) {
        return;
    }
    if (!line) {
        if (state->visible) {
            static_cast<void>(hud.set_visible(id, false).value());
        }
        return;
    }
    if (state->text != line->text) {
        static_cast<void>(hud.set_text(id, line->text).value());
    }
    if (line->fill && state->fill != *line->fill) {
        static_cast<void>(hud.set_fill(id, *line->fill).value());
    }
    if (!(state->style == line->style)) {
        static_cast<void>(hud.set_style(id, line->style).value());
    }
    if (!state->visible) {
        static_cast<void>(hud.set_visible(id, true).value());
    }
}

[[nodiscard]] float frame_seconds(engine_api::World& world) {
    const auto nanoseconds = world.resource<engine_api::VirtualTime>().delta_ns();
    return static_cast<float>(static_cast<double>(nanoseconds) / 1e9);
}

}  // namespace

void show_hud(engine_api::World& world) {
    const CrawlerHudConfig config = world.resource<CrawlerHudConfig>();
    const float tick_seconds = world.resource<engine_api::FixedTime>().timestep_seconds();
    const auto player = gameplay_api::local_player_id(world.resource<engine_api::NetLocalClient>(),
                                                      world.resource<gameplay_api::SoloPlayer>());
    std::optional<engine_api::Entity> body;
    if (player) {
        if (const auto playing = gameplay_api::playing_body(world, *player)) {
            body = playing->entity;
        }
    }
    // While item windows are open the bottom lines step aside: the windows need that room (in a short view such as a
    // browser's 1264 x 625 they ran over the bars).
    const auto* grids = world.try_resource<engine_api::UiGrids>();
    const bool windows_open = grids != nullptr && !grids->empty();
    const std::optional<engine_api::Entity> bottom = windows_open ? std::nullopt : body;
    const auto bar = [&config](std::string text, float fill, SrgbColor color) {
        return Line{.text = std::move(text), .fill = fill, .style = {.color = color, .panel = config.bar_background}};
    };
    const auto text_line = [&config](std::string text, SrgbColor color) {
        return Line{
            .text = std::move(text), .fill = std::nullopt, .style = {.color = color, .panel = config.bar_background}};
    };
    std::vector<std::pair<std::string_view, std::optional<Line>>> lines;
    const auto get = [&world](const std::optional<engine_api::Entity>& entity, const auto& tag) {
        using T = std::remove_cvref_t<decltype(tag)>;
        const T* found = entity ? world.try_get<const T>(*entity) : nullptr;
        return found != nullptr ? std::optional<T>(*found) : std::nullopt;
    };
    const auto health = get(bottom, gameplay_api::Health{});
    lines.emplace_back(health_widget,
                       health ? std::optional(bar(std::format("{} / {}", health->current(), health->max()),
                                                  bar_fill(health->current(), health->max()), config.health_color))
                              : std::nullopt);
    const auto vitals = get(bottom, gameplay_api::Vitals{});
    lines.emplace_back(stamina_widget, vitals ? std::optional(bar({}, bar_fill(vitals->stamina(), vitals->stamina_max),
                                                                  config.stamina_color))
                                              : std::nullopt);
    lines.emplace_back(mana_widget,
                       vitals && vitals->mana_max > 0
                           ? std::optional(bar({}, bar_fill(vitals->mana(), vitals->mana_max), config.mana_color))
                           : std::nullopt);
    const auto progress = get(bottom, gameplay_api::CharacterProgress{});
    lines.emplace_back(xp_widget,
                       progress ? std::optional(bar({}, bar_fill(progress->xp, progress->xp_to_next), config.xp_color))
                                : std::nullopt);
    lines.emplace_back(level_widget,
                       progress ? std::optional(Line{.text = std::to_string(progress->level),
                                                     .fill = std::nullopt,
                                                     .style = {.color = config.level_color, .panel = std::nullopt}})
                                : std::nullopt);
    const auto known = get(body, gameplay_api::KnownAbilities{}).value_or(gameplay_api::KnownAbilities{});
    const auto cooldowns = get(body, gameplay_api::AbilityCooldowns{}).value_or(gameplay_api::AbilityCooldowns{});
    const std::string abilities =
        ability_line(known.abilities, cooldowns, world.resource<gameplay_api::AbilityCatalog>(), tick_seconds,
                     gameplay_api::ability_key_labels(world.try_resource<engine_api::InputActions>()));
    lines.emplace_back(abilities_widget, !abilities.empty() && !windows_open
                                             ? std::optional(text_line(abilities, SrgbColor::white()))
                                             : std::nullopt);
    const auto channel = get(body, gameplay_api::Channel{});
    lines.emplace_back(
        channel_widget,
        channel ? std::optional(Line{.text = channel_line(*channel),
                                     .fill = channel->fraction(),
                                     .style = {.color = config.channel_color, .panel = config.bar_background}})
                : std::nullopt);
    auto notice = get(body, gameplay_api::ChannelNotice{});
    if (notice && notice->text.empty()) {
        notice.reset();
    }
    const float frame = frame_seconds(world);
    bool shown = false;
    {
        auto& memory = world.resource<ChannelNoticeMemory>();
        if (notice) {
            if (notice->serial != memory.serial) {
                memory.serial = notice->serial;
                memory.shown_seconds = 0.0F;
            } else {
                memory.shown_seconds += frame;
            }
        }
        shown = channel_notice_visible(memory.shown_seconds);
    }
    lines.emplace_back(channel_notice_widget, notice && shown && !channel
                                                  ? std::optional(text_line(notice->text, SrgbColor(1.0F, 0.75F, 0.3F)))
                                                  : std::nullopt);
    const auto protection = get(body, gameplay_api::Protection{});
    lines.emplace_back(protection_widget,
                       protection ? std::optional(text_line(protection_line(protection->ticks_left, tick_seconds),
                                                            SrgbColor(0.55F, 0.85F, 1.0F)))
                                  : std::nullopt);
    std::optional<std::string> announcement;
    if (const auto in_area = get(body, gameplay_api::InArea{})) {
        if (const gameplay_api::Area* area = world.resource<gameplay_api::MapAreas>().get(in_area->area.value)) {
            // The newest (least time gone), not the longest-lived: a long extraction notice must not hide a later
            // arrival.
            std::optional<std::pair<std::uint32_t, std::string>> best;
            world.for_each_named_in_name_order<const gameplay_api::Announcement, const engine_api::NetPose>(
                [&](engine_api::Entity entity, const gameplay_api::Announcement& each,
                    const engine_api::NetPose& pose) {
                    if (world.has<engine_api::RetiredEntity>(entity) ||
                        world.has<engine_api::RemoveNetEntity>(entity) || !area->contains(pose.translation)) {
                        return;
                    }
                    std::pair<std::uint32_t, std::string> key{each.age_ticks(), each.text};
                    if (!best || key < *best) {
                        best = std::move(key);
                    }
                });
            if (best) {
                announcement = best->second;
            }
        }
    }
    lines.emplace_back(announcement_widget, announcement
                                                ? std::optional(text_line(*announcement, SrgbColor(1.0F, 0.85F, 0.4F)))
                                                : std::nullopt);
    auto& hud = world.resource<engine_api::UiHud>();
    for (const auto& [id, line] : lines) {
        show(hud, id, line);
    }
}

}  // namespace retreat::modules_crawler_hud
