# Combat HUD (port of crates/retreat_module_combat_hud). Render only.
retreat_add_library(retreat_module_combat_hud
    src/commands.cpp src/config.cpp src/match_view.cpp src/module.cpp src/show.cpp src/view.cpp src/widgets.cpp)
target_link_libraries(retreat_module_combat_hud PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_combat_hud tests/combat_hud_test.cpp)
endif()
