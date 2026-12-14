cmake_minimum_required(VERSION 3.30...4.1)
project(retreat_modules LANGUAGES CXX)

# Off when a game fetches this repository, so it does not build the modules' tests.
option(RETREAT_MODULES_BUILD_TESTS "Build the modules' test executables" ${PROJECT_IS_TOP_LEVEL})
option(RETREAT_SANITIZE "Build with AddressSanitizer and UBSan (native only)" OFF)

include(retreat_deps.cmake)

if(RETREAT_MODULES_BUILD_TESTS)
    enable_testing()
    find_package(GTest CONFIG REQUIRED)
endif()

# Every library folder is one `retreat_<name>/` with its own CMakeLists.txt. Found by glob (not a list) so that
# module tasks running at once never edit the same line; targets link each other by name, so order is irrelevant.
file(GLOB retreat_library_lists CONFIGURE_DEPENDS LIST_DIRECTORIES false
    RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/retreat_*/CMakeLists.txt")
list(SORT retreat_library_lists)
foreach(library_list IN LISTS retreat_library_lists)
    get_filename_component(library_folder "${library_list}" DIRECTORY)
    add_subdirectory(${library_folder})
endforeach()
