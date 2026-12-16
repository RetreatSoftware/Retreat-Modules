# Accounts and characters (port of crates/retreat_module_account).
retreat_add_library(retreat_module_account
    src/commands.cpp src/identity.cpp src/module.cpp src/names.cpp src/records.cpp src/screen.cpp src/session.cpp)
target_link_libraries(retreat_module_account PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_account tests/account_test.cpp tests/network_test.cpp)
    target_link_libraries(retreat_module_account_test PRIVATE retreat_engine_netcore)
    # The Rust-written records are the repository's files, which a wasm test cannot read.
    if(NOT EMSCRIPTEN)
        target_sources(retreat_module_account_test PRIVATE tests/rust_records_test.cpp)
        get_filename_component(modules_root "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
        target_compile_definitions(retreat_module_account_test PRIVATE RETREAT_MODULES_ROOT="${modules_root}")
    endif()
endif()
