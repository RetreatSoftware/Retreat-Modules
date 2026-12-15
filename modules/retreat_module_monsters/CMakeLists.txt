# Monsters: server-driven enemies, attacks, specials, animation, sounds (CLAUDE.md "C++ modules").
retreat_add_library(retreat_module_monsters
    src/attack_data.cpp src/burst.cpp src/commands.cpp src/config.cpp src/decide.cpp src/fighting.cpp src/life.cpp
    src/mode.cpp src/model_data.cpp src/module.cpp src/shots.cpp src/special_data.cpp src/special_effects.cpp
    src/sounds.cpp src/special_rules.cpp src/special_tick.cpp src/think.cpp src/tmp_stubs.cpp)
target_link_libraries(retreat_module_monsters PUBLIC retreat_gameplay_api retreat_combat_kit retreat_engine_nav)
if(RETREAT_MODULES_BUILD_TESTS)
    find_package(nlohmann_json CONFIG REQUIRED)
    retreat_add_test(retreat_module_monsters tests/behaviour_test.cpp tests/burst_test.cpp tests/life_test.cpp tests/shapes_test.cpp tests/sounds_test.cpp tests/special_test.cpp)
    # The comparison with the Rust rules reads the repository's golden file, which a wasm test cannot.
    if(NOT EMSCRIPTEN)
        target_sources(retreat_module_monsters_test PRIVATE tests/golden_test.cpp)
        target_link_libraries(retreat_module_monsters_test PRIVATE nlohmann_json::nlohmann_json)
        get_filename_component(modules_root "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
        target_compile_definitions(retreat_module_monsters_test PRIVATE RETREAT_MODULES_ROOT="${modules_root}")
    endif()
endif()
