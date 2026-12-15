# A GameCamera over a player's shoulder (module `third_person_camera`).
retreat_add_library(retreat_module_third_person_camera
    src/commands.cpp src/follow.cpp src/module.cpp src/placement.cpp)
target_link_libraries(retreat_module_third_person_camera PUBLIC retreat_gameplay_api retreat_coresdk_math)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_third_person_camera tests/camera_test.cpp)
endif()
