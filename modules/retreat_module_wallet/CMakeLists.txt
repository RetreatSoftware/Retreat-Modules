# Wallet: every playing character's safe gold balance (port of crates/retreat_module_wallet).
retreat_add_library(retreat_module_wallet src/module.cpp)
target_link_libraries(retreat_module_wallet PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_wallet tests/wallet_test.cpp)
endif()
