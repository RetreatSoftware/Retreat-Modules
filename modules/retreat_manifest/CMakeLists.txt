# Module manifests (module.json): parser, checks against module source and the engine capability list. Port of the
# Rust crate retreat_manifest; depends only on nlohmann_json so Forge can use it without the engine.
find_package(nlohmann_json CONFIG REQUIRED)
retreat_add_library(retreat_manifest
    src/basics.cpp src/semver.cpp src/manifest.cpp src/source_scan.cpp src/dependencies.cpp src/validate.cpp
    src/workspace.cpp)
target_link_libraries(retreat_manifest PRIVATE nlohmann_json::nlohmann_json)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_manifest tests/schema_test.cpp tests/source_test.cpp)
    # The manifest check of this repository reads its files, which a wasm test cannot.
    if(NOT EMSCRIPTEN)
        target_sources(retreat_manifest_test PRIVATE tests/workspace_test.cpp tests/reference_coverage_test.cpp)
        get_filename_component(modules_root "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
        target_compile_definitions(retreat_manifest_test PRIVATE RETREAT_MODULES_ROOT="${modules_root}")
    endif()
endif()
