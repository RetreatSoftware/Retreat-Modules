// Menu module: a centered pause menu (panel `pause_menu`, hidden at the start) toggled by `menu.toggle`, which the
// action `menu_toggle` (Escape) runs.
#pragma once

#include <string_view>

#include "retreat_engine_api/app.hpp"

namespace retreat::modules_menu {

// Id of the menu panel in `ui.*` commands.
inline constexpr std::string_view menu_panel_id = "pause_menu";

void install_menu(engine_api::App& app);

}  // namespace retreat::modules_menu
