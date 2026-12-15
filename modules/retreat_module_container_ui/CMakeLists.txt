# Container UI: one grid UI for every item container of this machine's character (port of
# crates/retreat_module_container_ui). Render-only.
retreat_add_library(retreat_module_container_ui src/module.cpp)
target_link_libraries(retreat_module_container_ui PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_container_ui tests/container_ui_test.cpp)
endif()
