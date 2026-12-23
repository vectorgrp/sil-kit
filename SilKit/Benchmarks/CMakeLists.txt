# SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
#
# SPDX-License-Identifier: MIT

find_package(Threads REQUIRED)

remove_definitions(-DEXPORT_SilKitAPI)

# Participant process of the end-to-end benchmarks, started by RunBenchmarks.py. Uses only the public API.
add_executable(SilKitEndToEndBenchmark
    EndToEndBenchmark.cpp
    ProcessMetrics.hpp
)

target_link_libraries(SilKitEndToEndBenchmark
    PRIVATE SilKit::SilKit
    PRIVATE Threads::Threads
)

set_target_properties(SilKitEndToEndBenchmark PROPERTIES
    FOLDER "Benchmarks"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>"
)
