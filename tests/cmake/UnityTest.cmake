# add_unity_test(NAME <ctest name> TARGET <executable>
#                SOURCES <src>...
#                [LIBS <lib>...] [INCLUDES <dir>...] [DEFINES <def>...])
#
# Creates a Unity test executable, links it against Unity, registers it with
# CTest and adds it to the "tests" build target (see UNITY_TEST_TARGETS).
function(add_unity_test)
    cmake_parse_arguments(T "" "NAME;TARGET" "SOURCES;LIBS;INCLUDES;DEFINES" ${ARGN})

    add_executable(${T_TARGET} ${T_SOURCES})
    target_link_libraries(${T_TARGET} PRIVATE ${T_LIBS} unity)

    if(T_INCLUDES)
        target_include_directories(${T_TARGET} PRIVATE ${T_INCLUDES})
    endif()
    if(T_DEFINES)
        target_compile_definitions(${T_TARGET} PRIVATE ${T_DEFINES})
    endif()

    add_test(NAME ${T_NAME} COMMAND ${T_TARGET})
    if(TESTS_ENABLE_COVERAGE)
        set_tests_properties(${T_NAME} PROPERTIES
            FIXTURES_REQUIRED coverage_reset
        )
    endif()
    set_property(GLOBAL APPEND PROPERTY UNITY_TEST_TARGETS ${T_TARGET})
endfunction()
