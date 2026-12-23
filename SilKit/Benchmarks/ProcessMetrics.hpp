// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include <chrono>
#include <cstdint>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#else
#include <sys/resource.h>
#endif

namespace SilKitBenchmarks {

//! CPU time (user and kernel) consumed by this process so far.
inline auto ProcessCpuTime() -> std::chrono::nanoseconds;

//! Largest resident set size of this process so far.
inline auto PeakMemoryBytes() -> uint64_t;

//! Comparable between processes of one host: QueryPerformanceCounter or CLOCK_MONOTONIC.
inline auto MonotonicNow() -> std::chrono::nanoseconds;

// ================================================================================
//  Inline Implementations
// ================================================================================

#if defined(_WIN32)

auto ProcessCpuTime() -> std::chrono::nanoseconds
{
    FILETIME creation, exit, kernel, user;
    if (!GetProcessTimes(GetCurrentProcess(), &creation, &exit, &kernel, &user))
    {
        return {};
    }
    const auto ticks = [](const FILETIME& time) {
        return static_cast<int64_t>((static_cast<uint64_t>(time.dwHighDateTime) << 32) | time.dwLowDateTime);
    };
    return std::chrono::nanoseconds{(ticks(kernel) + ticks(user)) * 100};
}

auto PeakMemoryBytes() -> uint64_t
{
    PROCESS_MEMORY_COUNTERS counters{};
    if (!K32GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
    {
        return 0;
    }
    return counters.PeakWorkingSetSize;
}

#else

auto ProcessCpuTime() -> std::chrono::nanoseconds
{
    rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
    const auto duration = [](const timeval& time) {
        return std::chrono::seconds{time.tv_sec} + std::chrono::microseconds{time.tv_usec};
    };
    return duration(usage.ru_utime) + duration(usage.ru_stime);
}

auto PeakMemoryBytes() -> uint64_t
{
    rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
#if defined(__APPLE__)
    return static_cast<uint64_t>(usage.ru_maxrss);
#else
    return static_cast<uint64_t>(usage.ru_maxrss) * 1024;
#endif
}

#endif

auto MonotonicNow() -> std::chrono::nanoseconds
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch());
}

} // namespace SilKitBenchmarks
