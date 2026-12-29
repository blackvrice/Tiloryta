add_library(tiloryta_doctest_main STATIC main.cpp)
target_include_directories(tiloryta_doctest_main SYSTEM PUBLIC third_party)
target_compile_definitions(tiloryta_doctest_main PUBLIC DOCTEST_CONFIG_USE_STD_HEADERS)

function(tiloryta_add_test name)
    cmake_parse_arguments(ARG "" "LABEL" "SOURCES;LIBRARIES" ${ARGN})
    add_executable(${name} ${ARG_SOURCES})
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(${name} PRIVATE Tiloryta::Tiloryta ${ARG_LIBRARIES} tiloryta_doctest_main tiloryta_warnings)
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS ${ARG_LABEL})
endfunction()

tiloryta_add_test(tiloryta_unit_tests LABEL unit SOURCES
    unit/test_core.cpp unit/test_coordinate.cpp unit/test_tileset.cpp unit/test_chunk.cpp unit/test_tilemap.cpp
    unit/test_query.cpp unit/test_subgrid.cpp unit/test_autotile.cpp unit/test_editing.cpp
    unit/test_rendering.cpp unit/test_navigation.cpp unit/test_validation.cpp unit/test_binary.cpp
    unit/test_allocation.cpp unit/test_v0_2.cpp)
tiloryta_add_test(tiloryta_world_tests LABEL integration SOURCES integration/test_world.cpp regression/test_golden.cpp)

if(TILORYTA_BUILD_IO)
    tiloryta_add_test(tiloryta_io_tests LABEL integration SOURCES integration/test_io.cpp LIBRARIES Tiloryta::IO)
endif()
if(TILORYTA_BUILD_TOOLS)
    add_test(NAME tiloryta_cli_tests COMMAND ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:tiloryta_cli>
        -DWORK=${CMAKE_CURRENT_BINARY_DIR}/cli-$<CONFIG> -P ${CMAKE_CURRENT_SOURCE_DIR}/integration/cli.cmake)
    set_tests_properties(tiloryta_cli_tests PROPERTIES LABELS integration)
endif()
