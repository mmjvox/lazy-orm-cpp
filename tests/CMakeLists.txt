cmake_minimum_required(VERSION 3.15)

project(lazy-orm-tests LANGUAGES CXX)


Include(FetchContent)
FetchContent_Declare(
  Catch2
  GIT_REPOSITORY https://github.com/catchorg/Catch2.git
  GIT_TAG        v3.3.1 # or a later release
)
FetchContent_MakeAvailable(Catch2)

file(GLOB_RECURSE CppFiles RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)

include(CTest)
list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
include(Catch)

foreach(each_file ${CppFiles})
    string(REPLACE ".cpp" "" EACH_NAME ${each_file})
    string(REPLACE "/" "_" EACH_NAME ${EACH_NAME})
    add_executable(${EACH_NAME} ${each_file})
    target_compile_definitions(${EACH_NAME} PRIVATE $<$<CONFIG:Debug>:DEBUG_MODE>)
    target_link_libraries(${EACH_NAME} PRIVATE lazyorm Catch2::Catch2WithMain)
    if(LAZYORM_COVERAGE)
        target_compile_options(${EACH_NAME} PRIVATE --coverage)
        target_link_options(${EACH_NAME} PRIVATE --coverage)
    endif()
    catch_discover_tests(${EACH_NAME})
endforeach()

if(NOT CMAKE_CROSSCOMPILING AND EXISTS "${lazyorm_SOURCE_DIR}/lazy-variant/CMakeLists.txt")
    add_test(NAME lazyorm.package COMMAND "${CMAKE_COMMAND}"
        "-DSOURCE=${lazyorm_SOURCE_DIR}" "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/package-$<CONFIG>"
        "-DGENERATOR=${CMAKE_GENERATOR}" "-DPLATFORM=${CMAKE_GENERATOR_PLATFORM}"
        "-DTOOLSET=${CMAKE_GENERATOR_TOOLSET}" "-DCOMPILER=${CMAKE_CXX_COMPILER}"
        "-DCONFIG=$<CONFIG>" -P "${CMAKE_CURRENT_SOURCE_DIR}/package/check.cmake")
    add_test(NAME lazyorm.package.shared COMMAND "${CMAKE_COMMAND}"
        "-DSOURCE=${lazyorm_SOURCE_DIR}" "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/package-shared-$<CONFIG>"
        "-DGENERATOR=${CMAKE_GENERATOR}" "-DPLATFORM=${CMAKE_GENERATOR_PLATFORM}"
        "-DTOOLSET=${CMAKE_GENERATOR_TOOLSET}" "-DCOMPILER=${CMAKE_CXX_COMPILER}"
        "-DCONFIG=$<CONFIG>" "-DSHARED_LIBS=ON" -P "${CMAKE_CURRENT_SOURCE_DIR}/package/check.cmake")
endif()
