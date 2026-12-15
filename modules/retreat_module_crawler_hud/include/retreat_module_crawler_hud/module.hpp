// Crawler HUD (crawler plan phase 4): what this machine's character is, drawn with the engine's HUD bars and text.
// Render only: derived every frame from shared contract state, it never changes the game; each part is hidden when its
// state is absent (no module gives it), so the layout re-flows.
//
// - Bottom center: the vitals, one compact unit (decided with the user 2026-12-09: four bars of equal height with
//   "Health 148 / 164" in each were hard to read and took too much room). The engine stack `chud_vitals` holds, in one
//   frame from the top: health (thick, the only one with numbers: "148 / 164", from Health), stamina and mana (Vitals,
//   thin, no text) and experience (thinnest, no text, from CharacterProgress); a diamond badge left of it shows the
//   level. Each bar's height is CrawlerHudConfig; a missing pool (no mana) closes its gap. Bottom left: the ability
//   line (each known ability with its key 1 to 4 and "ready" or its cooldown in seconds, from KnownAbilities,
//   AbilityCooldowns and the game's AbilityCatalog); beside the bars it takes no height from the item windows.
// - The bottom lines (bars and abilities) step aside while item windows are open (the engine's UiGrids shows any), so
//   the windows keep the room they need in a short view.
// - Middle: "Protected N s" while the contract's Protection lasts.
// - Bottom center, above the health bar: the progress bar of a timed interaction (the contract's Channel: "Extracting
//   62%") with, above it for channel_notice_seconds after it ends early, why (ChannelNotice). The channel bar does not
//   step aside for item windows (opening one does not cancel it).
// - Top center: the newest Announcement (least time gone, Announcement::age_ticks) this machine receives in its
//   character's area (the engine sends a dungeon's announcements only to those in it).
//
// With CrawlerHudConfig::cover_text_readouts (on by default) the facts drawn here are left out of the phase 3 modules'
// text readouts at the top right (contract ReadoutsCovered): health, stamina and mana, level and experience,
// abilities. The stats and weapon lines stay there.
#pragma once

#include <string_view>

#include "retreat_engine_api/app.hpp"
#include "retreat_module_crawler_hud/config.hpp"
#include "retreat_module_crawler_hud/lines.hpp"

namespace retreat::modules_crawler_hud {

// The engine stack the vitals bars share.
inline constexpr std::string_view vitals_stack = "chud_vitals";
// The level badge beside the vitals (sorts before the bars; a badge is placed by its stack).
inline constexpr std::string_view level_widget = "chud_0_level";
inline constexpr std::string_view xp_widget = "chud_1_xp";
inline constexpr std::string_view mana_widget = "chud_2_mana";
inline constexpr std::string_view stamina_widget = "chud_3_stamina";
inline constexpr std::string_view health_widget = "chud_4_health";
inline constexpr std::string_view abilities_widget = "chud_5_abilities";
inline constexpr std::string_view channel_widget = "chud_channel";
inline constexpr std::string_view channel_notice_widget = "chud_channel_notice";
inline constexpr std::string_view protection_widget = "chud_protection";
inline constexpr std::string_view announcement_widget = "chud_announcement";

void install_crawler_hud(engine_api::App& app);

}  // namespace retreat::modules_crawler_hud
