# Stamina and mana pools: maximums from stats, regeneration, readout (port of crates/retreat_module_vitals).
retreat_add_library(retreat_module_vitals src/commands.cpp src/module.cpp src/regen.cpp src/systems.cpp)
target_link_libraries(retreat_module_vitals PUBLIC retreat_gameplay_api retreat_combat_kit)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_vitals tests/vitals_test.cpp)
    # The comparison with the Rust build reads the repository's files, which a wasm test cannot.
    if(NOT EMSCRIPTEN)
        find_package(nlohmann_json CONFIG REQUIRED)
        target_sources(retreat_module_vitals_test PRIVATE tests/golden_test.cpp)
        target_link_libraries(retreat_module_vitals_test PRIVATE nlohmann_json::nlohmann_json)
        get_filename_component(modules_root "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
        target_compile_definitions(retreat_module_vitals_test PRIVATE RETREAT_MODULES_ROOT="${modules_root}")
    endif()
endif()
