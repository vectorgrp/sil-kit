# SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
#
# SPDX-License-Identifier: MIT

################################################################################
# Helper Functions
################################################################################

set(_SilKitTest_BASE_DIR "${CMAKE_CURRENT_LIST_DIR}" CACHE INTERNAL "" FORCE)

include(GoogleTest)

# CTest asks the built executable for its test cases and registers one entry per case, so suites need no
# registration of their own. LABEL is attached to every entry; CI selects tests by label
# ("unit", "integration", "functional").
function(add_silkit_test_executable SILKIT_TEST_EXECUTABLE_NAME)
    if(NOT ${SILKIT_BUILD_TESTS})
        return()
    endif()

    cmake_parse_arguments(arg "" "LABEL" "" ${ARGN})
    if(NOT arg_LABEL)
        message(FATAL_ERROR "SIL Kit: add_silkit_test_executable(${SILKIT_TEST_EXECUTABLE_NAME}) requires a LABEL")
    endif()

    if(CMAKE_VERSION VERSION_LESS 3.18)
        message(FATAL_ERROR "SIL Kit: building the tests requires CMake 3.18 or newer (found ${CMAKE_VERSION}). "
            "Set SILKIT_BUILD_TESTS=OFF to build without tests.")
    endif()

    # If we can bump our required CMake version to 3.17 we can use
    # CMAKE_CURRENT_FUNCTION_LIST_DIR
    # to get the directory this file (SilKitTest.cmake) resides in.

    add_executable(
        "${SILKIT_TEST_EXECUTABLE_NAME}"
        "${_SilKitTest_BASE_DIR}/SilKitTest/SilKitTestMain.cpp"
    )

    target_link_libraries("${SILKIT_TEST_EXECUTABLE_NAME}"
        PRIVATE SilKit::SilKitInterface
        PRIVATE gtest
        PRIVATE gmock
    )

    target_compile_definitions("${SILKIT_TEST_EXECUTABLE_NAME}"
        PRIVATE UNIT_TEST
    )

    set_property(TARGET "${SILKIT_TEST_EXECUTABLE_NAME}" PROPERTY FOLDER "Tests")

    set(dummyConfig "${CMAKE_CURRENT_BINARY_DIR}/${SILKIT_TEST_EXECUTABLE_NAME}.dummyconfig")
    file(TOUCH "${dummyConfig}")

    set_target_properties("${SILKIT_TEST_EXECUTABLE_NAME}" PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>"
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>"
        SILKIT_TEST_CONFIGURATION_FILES "${dummyConfig}"
    )

    add_custom_command(
        TARGET ${SILKIT_TEST_EXECUTABLE_NAME} POST_BUILD
        COMMAND
            ${CMAKE_COMMAND} -E copy
                $<TARGET_PROPERTY:${SILKIT_TEST_EXECUTABLE_NAME},SILKIT_TEST_CONFIGURATION_FILES>
                $<TARGET_FILE_DIR:${SILKIT_TEST_EXECUTABLE_NAME}>/
        COMMAND_EXPAND_LISTS
    )

    if (MSVC)
        target_compile_options("${SILKIT_TEST_EXECUTABLE_NAME}" PRIVATE "/bigobj")
    endif(MSVC)

    # PRE_TEST lists the cases when ctest runs. The default, POST_BUILD, would run the executable while
    # building, which fails when cross-compiling or before the DLLs it needs have been copied next to it.
    #
    # TIMEOUT bounds every case so a hung test (e.g. a time-sync regression that never reaches its shutdown
    # condition) fails instead of waiting for CTest's implicit 1500s default. Sanitizer builds are much
    # slower, hence the generous value.
    gtest_discover_tests("${SILKIT_TEST_EXECUTABLE_NAME}"
        DISCOVERY_MODE PRE_TEST
        DISCOVERY_TIMEOUT 60
        WORKING_DIRECTORY "$<TARGET_FILE_DIR:${SILKIT_TEST_EXECUTABLE_NAME}>"
        XML_OUTPUT_DIR "${CMAKE_BINARY_DIR}/gtestresults/${SILKIT_TEST_EXECUTABLE_NAME}/"
        PROPERTIES LABELS "${arg_LABEL}" TIMEOUT 600
    )
endfunction()

# Adds test sources, and the libraries and configuration files they need, to a test executable.
function(add_silkit_test_to_executable SILKIT_TEST_EXECUTABLE_NAME)
    if(NOT ${SILKIT_BUILD_TESTS})
        return()
    endif()

    cmake_parse_arguments(arg "" "" "SOURCES;LIBS;CONFIGS" ${ARGN})
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "SIL Kit: add_silkit_test_to_executable(${SILKIT_TEST_EXECUTABLE_NAME}) got unknown "
            "arguments: ${arg_UNPARSED_ARGUMENTS}")
    endif()

    target_sources("${SILKIT_TEST_EXECUTABLE_NAME}" PRIVATE ${arg_SOURCES})

    target_link_libraries("${SILKIT_TEST_EXECUTABLE_NAME}" PRIVATE ${arg_LIBS})

    foreach(config ${arg_CONFIGS})
        get_filename_component(configPath "${config}" ABSOLUTE)
        set_property(TARGET "${SILKIT_TEST_EXECUTABLE_NAME}" APPEND PROPERTY SILKIT_TEST_CONFIGURATION_FILES "${configPath}")
    endforeach()
endfunction()
