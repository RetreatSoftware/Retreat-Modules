# Extraction portals: they open by chance in a dungeon, and a channel at one returns a character to the city (CLAUDE.md "C++ modules").
retreat_add_library(retreat_module_extraction_portals
    src/channel.cpp src/looks.cpp src/module.cpp src/portals.cpp src/sounds.cpp)
target_link_libraries(retreat_module_extraction_portals PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_extraction_portals tests/network_test.cpp tests/portal_test.cpp)
    target_link_libraries(retreat_module_extraction_portals_test PRIVATE retreat_engine_netcore)
    # The replay of the Rust dice reads the repository's golden file, which a wasm test cannot.
    if(NOT EMSCRIPTEN)
        find_package(nlohmann_json CONFIG REQUIRED)
        target_sources(retreat_module_extraction_portals_test PRIVATE tests/golden_test.cpp)
        target_link_libraries(retreat_module_extraction_portals_test PRIVATE nlohmann_json::nlohmann_json)
        get_filename_component(modules_root "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
        target_compile_definitions(retreat_module_extraction_portals_test PRIVATE RETREAT_MODULES_ROOT="${modules_root}")
    endif()
endif()
