# The module resolver: a selection of module ids to a build plan. Port of the Rust crate retreat_resolver.
retreat_add_library(retreat_resolver src/resolve.cpp)
target_link_libraries(retreat_resolver PUBLIC retreat_manifest)
if(RETREAT_MODULES_BUILD_TESTS)
    find_package(nlohmann_json CONFIG REQUIRED)
    retreat_add_test(retreat_resolver tests/resolve_test.cpp)
    # The comparison with the Rust resolver reads the repository's files, which a wasm test cannot.
    if(NOT EMSCRIPTEN)
        target_sources(retreat_resolver_test PRIVATE tests/golden_test.cpp)
        target_link_libraries(retreat_resolver_test PRIVATE nlohmann_json::nlohmann_json)
        get_filename_component(modules_root "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
        target_compile_definitions(retreat_resolver_test PRIVATE RETREAT_MODULES_ROOT="${modules_root}")
    endif()
endif()
