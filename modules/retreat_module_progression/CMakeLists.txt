# Experience, levels, classes and stats, saved with the character (port of crates/retreat_module_progression).
retreat_add_library(retreat_module_progression
    src/commands.cpp src/module.cpp src/sounds.cpp src/systems.cpp src/ui.cpp src/xp.cpp)
target_link_libraries(retreat_module_progression PUBLIC retreat_gameplay_api retreat_combat_kit)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_progression tests/progression_test.cpp tests/network_test.cpp)
    target_link_libraries(retreat_module_progression_test PRIVATE retreat_engine_netcore)
    # The comparison with the Rust build reads the repository's files, which a wasm test cannot.
    if(NOT EMSCRIPTEN)
        find_package(nlohmann_json CONFIG REQUIRED)
        target_sources(retreat_module_progression_test PRIVATE tests/golden_test.cpp)
        target_link_libraries(retreat_module_progression_test PRIVATE nlohmann_json::nlohmann_json)
        get_filename_component(modules_root "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
        target_compile_definitions(retreat_module_progression_test PRIVATE RETREAT_MODULES_ROOT="${modules_root}")
    endif()
endif()
