# SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
#
# SPDX-License-Identifier: MIT

# SilKitConfig: header-only YAML/JSON (de)serialization on top of the bundled rapidyaml.
# It does not depend on SIL Kit. The SilKit-Source package ships this folder; the binary package
# installs none of its headers and exports no target for it.
# Other projects can copy this folder and add it with add_subdirectory().

# A project that adds both its own copy and the SIL Kit tree builds everything, SIL Kit included,
# against the copy added first. So the two must be the same: the content is hashed, and a second
# copy with a different hash stops the configure step.
file(GLOB_RECURSE silkitconfig_files RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/include/*.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/rapidyaml/*
)
set(silkitconfig_content "")
foreach (file IN LISTS silkitconfig_files)
    file(SHA256 ${CMAKE_CURRENT_SOURCE_DIR}/${file} file_hash)
    string(APPEND silkitconfig_content "${file}:${file_hash}\n")
endforeach ()
string(SHA256 silkitconfig_hash "${silkitconfig_content}")

if (TARGET SilKitConfig)
    get_property(silkitconfig_first_dir GLOBAL PROPERTY SILKITCONFIG_SOURCE_DIR)
    get_property(silkitconfig_first_hash GLOBAL PROPERTY SILKITCONFIG_CONTENT_HASH)
    if (NOT silkitconfig_hash STREQUAL silkitconfig_first_hash)
        message(FATAL_ERROR
            "SilKitConfig in ${CMAKE_CURRENT_SOURCE_DIR} differs from the one already added from "
            "${silkitconfig_first_dir}. Use the same copy of the SilKitConfig folder in both places.")
    endif ()
    return()
endif ()
set_property(GLOBAL PROPERTY SILKITCONFIG_SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR})
set_property(GLOBAL PROPERTY SILKITCONFIG_CONTENT_HASH ${silkitconfig_hash})

# Always the bundled rapidyaml: the headers need its version and its error callbacks, which no
# check on a rapidyaml target from the parent project could tell.
add_subdirectory(ThirdParty/rapidyaml)
# A shared library, SIL Kit's among them, must be able to link it, also when the project
# that adds this folder doesn't build position-independent code.
set_target_properties(rapidyaml-static PROPERTIES POSITION_INDEPENDENT_CODE ON)
add_library(rapidyaml ALIAS rapidyaml-static)

add_library(SilKitConfig INTERFACE)
add_library(SilKitConfig::SilKitConfig ALIAS SilKitConfig)

target_include_directories(SilKitConfig
    INTERFACE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

# rapidyaml carries its include directory and RYML_DEFAULT_CALLBACK_USES_EXCEPTIONS=1.
target_link_libraries(SilKitConfig INTERFACE rapidyaml)
target_compile_features(SilKitConfig INTERFACE cxx_std_17)

file(GLOB_RECURSE SILKITCONFIG_HEADERS ${CMAKE_CURRENT_SOURCE_DIR}/include/*.hpp)
add_custom_target(SilKitConfigApi SOURCES ${SILKITCONFIG_HEADERS})
