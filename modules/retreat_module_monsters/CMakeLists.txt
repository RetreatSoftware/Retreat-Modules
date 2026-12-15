# Monsters: server-driven enemies, attacks, specials, animation, sounds (CLAUDE.md "C++ modules").
retreat_add_library(retreat_module_monsters
    src/attack_data.cpp src/burst.cpp src/commands.cpp src/config.cpp src/decide.cpp src/fighting.cpp src/life.cpp
    src/mode.cpp src/model_data.cpp src/module.cpp src/shots.cpp src/special_data.cpp src/special_effects.cpp
    src/special_rules.cpp src/special_tick.cpp src/think.cpp src/tmp_stubs.cpp
    src/animate.cpp src/animate_system.cpp src/commands_looks.cpp src/install_looks.cpp src/looks.cpp src/marks.cpp
    src/projectile_looks.cpp src/show_marks.cpp src/telegraphs.cpp)
target_link_libraries(retreat_module_monsters PUBLIC retreat_gameplay_api retreat_combat_kit retreat_engine_nav)
if(RETREAT_MODULES_BUILD_TESTS)
    # The simulation, sounds, golden and network test files are listed here (sources may follow in target_sources).
    retreat_add_test(retreat_module_monsters)
endif()
# The looks half's tests (animate.rs, looks.rs, the drawing part of special.rs, tests/monsters/art_zones.rs).
if(RETREAT_MODULES_BUILD_TESTS)
    target_sources(retreat_module_monsters_test PRIVATE tests/animate_test.cpp tests/looks_test.cpp tests/marks_test.cpp)
endif()
