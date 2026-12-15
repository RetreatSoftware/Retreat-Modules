# A GameCamera at a player's eyes (module `first_person_camera`).
retreat_add_library(retreat_module_first_person_camera src/commands.cpp src/follow.cpp src/module.cpp)
target_link_libraries(retreat_module_first_person_camera PUBLIC retreat_gameplay_api retreat_coresdk_math)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_first_person_camera tests/camera_test.cpp)
endif()
