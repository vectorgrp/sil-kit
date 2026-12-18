# SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
#
# SPDX-License-Identifier: MIT

################################################################################
# Helper Functions
################################################################################

set(_SilKitTest_BASE_DIR "${CMAKE_CURRENT_LIST_DIR}" CACHE INTERNAL "" FORCE)

# LABEL is attached to every CTest entry of the executable; CI selects tests by label
# ("unit", "integration", "functional").
function(add_silkit_test_executable SILKIT_TEST_EXECUTABLE_NAME)
    if(NOT ${SILKIT_BUILD_TESTS})
        return()
    endif()

    cmake_parse_arguments(arg "" "LABEL" "" ${ARGN})
    if(NOT arg_LABEL)
        message(FATAL_ERROR "SIL Kit: add_silkit_test_executable(${SILKIT_TEST_EXECUTABLE_NAME}) requires a LABEL")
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
        SILKIT_TEST_LABEL "${arg_LABEL}"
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
endfunction()

function(add_silkit_test_to_executable SILKIT_TEST_EXECUTABLE_NAME)
    if(NOT ${SILKIT_BUILD_TESTS})
        return()
    endif()

    set(sva TIMEOUT GTEST_FILTER)
    set(mva SOURCES LIBS CONFIGS TESTSUITE_NAME)

    cmake_parse_arguments(arg
        ""
        "${sva}"
        "${mva}"
        ${ARGN}
    )

    # Bound every CTest entry so a hung test (e.g. a time-sync regression that never reaches its
    # shutdown condition) fails fast instead of waiting for CTest's implicit 1500s default. Each
    # entry runs a whole gtest suite and sanitizer builds are much slower, hence the generous
    # default. Callers may override per suite with TIMEOUT.
    if(NOT DEFINED arg_TIMEOUT)
        set(arg_TIMEOUT 600)
    endif()

    get_target_property(testLabel "${SILKIT_TEST_EXECUTABLE_NAME}" SILKIT_TEST_LABEL)

    target_sources("${SILKIT_TEST_EXECUTABLE_NAME}" PRIVATE ${arg_SOURCES})

    target_link_libraries("${SILKIT_TEST_EXECUTABLE_NAME}" PRIVATE ${arg_LIBS})

    foreach(config ${arg_CONFIGS})
        get_filename_component(configPath "${config}" ABSOLUTE)
        set_property(TARGET "${SILKIT_TEST_EXECUTABLE_NAME}" APPEND PROPERTY SILKIT_TEST_CONFIGURATION_FILES "${configPath}")
    endforeach()

    # initialize the list of test suite names with the multi-value argument
    set(testSuiteNames "${arg_TESTSUITE_NAME}")

    # add each matching TU name as a test suite name
    foreach(translationUnit ${arg_SOURCES})
        if (NOT ${translationUnit} MATCHES .*Test_.*\.cpp$)
            continue()
        endif ()

        get_filename_component(tuName "${translationUnit}" NAME_WE)
        list(APPEND testSuiteNames "${tuName}")
    endforeach()

    # strip each test suite name and remove duplicates
    list(TRANSFORM testSuiteNames STRIP)
    list(REMOVE_DUPLICATES testSuiteNames)

    # check that the test has at least a single test suite name
    list(LENGTH testSuiteNames numberOfTestSuiteNames)
    if (numberOfTestSuiteNames EQUAL 0)
        message(FATAL_ERROR "SIL Kit: No test suites were added to ${SILKIT_TEST_EXECUTABLE_NAME}")
    endif ()
    if(DEFINED arg_GTEST_FILTER AND NOT numberOfTestSuiteNames EQUAL 1)
        message(FATAL_ERROR "SIL Kit: GTEST_FILTER requires exactly one CTest entry")
    endif()

    # use the test suite names to add tests (CTest)
    foreach (testSuite ${testSuiteNames})
        message(VERBOSE "-- SIL Kit: CTest ${testSuite} (${SILKIT_TEST_EXECUTABLE_NAME})")

        set(gtestFilter "${testSuite}.*")
        if(DEFINED arg_GTEST_FILTER)
            set(gtestFilter "${arg_GTEST_FILTER}")
        endif()
        add_test(
            NAME "${testSuite}"
            COMMAND
                "${SILKIT_TEST_EXECUTABLE_NAME}"
                "--gtest_output=xml:${testSuite}_gtestresults.xml"
                "--gtest_filter=${gtestFilter}"
            WORKING_DIRECTORY $<TARGET_FILE_DIR:${SILKIT_TEST_EXECUTABLE_NAME}>
        )

        set_tests_properties("${testSuite}" PROPERTIES TIMEOUT ${arg_TIMEOUT} LABELS "${testLabel}")
    endforeach ()
endfunction()
