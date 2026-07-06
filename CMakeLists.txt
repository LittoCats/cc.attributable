######################################################################
# @author      : 程巍巍 (littocats@gmail.com)
# @file        : CMakeLists
# @created     : Friday May 29, 2026 13:10:47    
#
# @uuid        : ea2eaef92f0f85ae0601b0af0f1373dd
######################################################################


cmake_minimum_required(VERSION 3.25)
project(attributable VERSION 1.0.0)

if (MSVC)
    add_compile_options("$<$<C_COMPILER_ID:MSVC>:/utf-8>")
    add_compile_options("$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
endif ()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT TARGET typo::typo)
    add_subdirectory(
        ${CMAKE_CURRENT_LIST_DIR}/../typo
        ${CMAKE_BINARY_DIR}/build/typo
    )
endif()

get_target_property(typo_inc typo INTERFACE_INCLUDE_DIRECTORIES)

add_library(${PROJECT_NAME} INTERFACE)
add_library(${PROJECT_NAME}::${PROJECT_NAME} ALIAS ${PROJECT_NAME})
set_target_properties(${PROJECT_NAME} PROPERTIES EXPORT_NAME "attributable")

target_include_directories(${PROJECT_NAME}
    INTERFACE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_LIST_DIR}/include>
        $<INSTALL_INTERFACE:include>
)
target_link_libraries(${PROJECT_NAME} INTERFACE typo::typo)

if (EXISTS "${CMAKE_CURRENT_LIST_DIR}/__test__")
    enable_testing()
    add_executable(${PROJECT_NAME}_test
        "__test__/__main__.cc"
        "__test__/attributable.test.cc"
    )
    target_link_libraries(${PROJECT_NAME}_test PRIVATE ${PROJECT_NAME})
    add_test(NAME ${PROJECT_NAME}_test COMMAND ${PROJECT_NAME}_test)
endif ()
