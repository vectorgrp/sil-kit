# SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
#
# SPDX-License-Identifier: MIT

# SilKitConfig: header-only YAML/JSON (de)serialization on top of the bundled rapidyaml.
# It does not depend on SIL Kit. The SilKit-Source package ships this folder; the binary package
# installs none of its headers and exports no target for it.
# Other projects can copy this folder and add it with add_subdirectory().

# A project that adds both its own copy and the SIL Kit tree gets the first one added.
if (TARGET SilKitConfig)
    return()
endif ()

if (NOT TARGET rapidyaml)
    add_subdirectory(ThirdParty/rapidyaml)
    # A shared library, SIL Kit's among them, must be able to link it, also when the project
    # that adds this folder first doesn't build position-independent code.
    set_target_properties(rapidyaml-static PROPERTIES POSITION_INDEPENDENT_CODE ON)
    add_library(rapidyaml ALIAS rapidyaml-static)
endif ()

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
