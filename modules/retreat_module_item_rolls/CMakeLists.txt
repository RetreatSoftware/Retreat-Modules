# Item rolls: items.grant, items.grant_test, items.grant_gold (port of crates/retreat_module_item_rolls).
retreat_add_library(retreat_module_item_rolls src/module.cpp)
target_link_libraries(retreat_module_item_rolls PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_item_rolls tests/item_rolls_test.cpp)
    # The comparison with the Rust rolls reads the repository's golden files, which a wasm test cannot.
    if(NOT EMSCRIPTEN)
        find_package(nlohmann_json CONFIG REQUIRED)
        target_sources(retreat_module_item_rolls_test PRIVATE tests/golden_test.cpp)
        target_link_libraries(retreat_module_item_rolls_test PRIVATE nlohmann_json::nlohmann_json)
        get_filename_component(modules_root "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
        target_compile_definitions(retreat_module_item_rolls_test PRIVATE RETREAT_MODULES_ROOT="${modules_root}"
                                   RETREAT_REFERENCE_DIR="${modules_root}/migration/reference")
        target_include_directories(retreat_module_item_rolls_test PRIVATE "${modules_root}/modules/golden")
    endif()
endif()
