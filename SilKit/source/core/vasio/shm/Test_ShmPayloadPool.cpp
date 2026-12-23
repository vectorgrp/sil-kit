// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "gtest/gtest.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <optional>
#include <set>
#include <thread>
#include <vector>

#include "core/vasio/shm/SharedMemorySegment.hpp"
#include "core/vasio/shm/ShmPayloadPool.hpp"

namespace {

using namespace VSilKit;

constexpr size_t MiB = 1024 * 1024;

struct Test_ShmPayloadPool : testing::Test
{
    void SetUp() override
    {
        if (!SharedMemorySegment::IsSupported())
        {
            GTEST_SKIP() << "shared memory is not supported on this platform";
        }
    }
};

auto IsShared(const ShmPayloadPool& pool, const PayloadBuffer& buffer) -> bool
{
    return pool.Locate(buffer.bytes).has_value();
}

TEST_F(Test_ShmPayloadPool, another_process_finds_the_payload_at_its_location)
{
    ShmPayloadPool pool{16 * MiB};
    auto first = pool.Allocate(5000);
    auto second = pool.Allocate(5000);
    ASSERT_EQ(second.bytes.size(), 5000u);
    std::memset(first.bytes.data(), 1, first.bytes.size());
    std::memset(second.bytes.data(), 2, second.bytes.size());

    const auto location = pool.Locate(second.bytes);
    ASSERT_TRUE(location.has_value());
    const auto segments = pool.Segments();
    ASSERT_EQ(segments.size(), 1u);
    ASSERT_EQ(segments[0].id, location->segmentId);

    const auto opened = SharedMemorySegment::Open(segments[0].name, static_cast<size_t>(segments[0].size),
                                                  SharedMemorySegment::Access::ReadOnly);
    const auto* bytes = opened.Data() + location->offset;
    EXPECT_TRUE(std::all_of(bytes, bytes + 5000, [](auto byte) { return byte == 2; }));
}

TEST_F(Test_ShmPayloadPool, a_part_of_a_payload_has_a_location)
{
    ShmPayloadPool pool{16 * MiB};
    const auto buffer = pool.Allocate(5000);

    const auto whole = pool.Locate(buffer.bytes);
    const auto part = pool.Locate({buffer.bytes.data() + 100, 10});

    ASSERT_TRUE(whole.has_value() && part.has_value());
    EXPECT_EQ(part->offset, whole->offset + 100);
}

TEST_F(Test_ShmPayloadPool, foreign_memory_has_no_location)
{
    ShmPayloadPool pool{16 * MiB};
    ShmPayloadPool otherPool{16 * MiB};
    const auto buffer = pool.Allocate(2000);
    const std::vector<uint8_t> heap(10);

    EXPECT_FALSE(pool.Locate(heap).has_value());
    EXPECT_FALSE(otherPool.Locate(buffer.bytes).has_value());
    // starts in the segment, but does not end there
    EXPECT_FALSE(pool.Locate({buffer.bytes.data(), 100 * MiB}).has_value());
}

TEST_F(Test_ShmPayloadPool, released_memory_is_reused)
{
    ShmPayloadPool pool{16 * MiB};
    auto buffer = pool.Allocate(64 * 1024);
    const auto* address = buffer.bytes.data();
    const auto mappedSize = pool.MappedSize();

    for (int i = 0; i < 1000; ++i)
    {
        buffer = {};
        buffer = pool.Allocate(64 * 1024);
        ASSERT_EQ(buffer.bytes.data(), address);
    }
    EXPECT_EQ(pool.MappedSize(), mappedSize);
}

TEST_F(Test_ShmPayloadPool, payloads_do_not_overlap)
{
    ShmPayloadPool pool{64 * MiB};
    std::vector<PayloadBuffer> buffers;
    for (size_t size = 1024; size < 200'000; size = size * 5 / 4 + 1)
    {
        for (int i = 0; i < 3; ++i)
        {
            buffers.push_back(pool.Allocate(size));
            ASSERT_EQ(buffers.back().bytes.size(), size);
            EXPECT_EQ(reinterpret_cast<uintptr_t>(buffers.back().bytes.data()) % 64, 0u);
        }
    }
    EXPECT_EQ(pool.HeapFallbackCount(), 0u);

    std::sort(buffers.begin(), buffers.end(),
              [](const auto& lhs, const auto& rhs) { return lhs.bytes.data() < rhs.bytes.data(); });
    for (size_t i = 1; i < buffers.size(); ++i)
    {
        EXPECT_LE(buffers[i - 1].bytes.data() + buffers[i - 1].bytes.size(), buffers[i].bytes.data());
    }
}

TEST_F(Test_ShmPayloadPool, memory_for_one_size_grows_with_the_demand)
{
    ShmPayloadPool pool{64 * MiB};
    std::vector<PayloadBuffer> buffers;

    buffers.push_back(pool.Allocate(1024));
    EXPECT_LE(pool.MappedSize(), MiB / 4);

    for (int i = 0; i < 16 * 1024; ++i)
    {
        buffers.push_back(pool.Allocate(1024));
    }
    EXPECT_EQ(pool.HeapFallbackCount(), 0u);
    EXPECT_LE(pool.MappedSize(), 20 * MiB);
    EXPECT_LE(pool.Segments().size(), 10u);
}

TEST_F(Test_ShmPayloadPool, pool_grows_up_to_its_limit_and_then_uses_the_heap)
{
    ShmPayloadPool pool{10 * MiB};
    std::vector<PayloadBuffer> buffers;
    for (int i = 0; i < 12; ++i)
    {
        buffers.push_back(pool.Allocate(MiB));
        ASSERT_EQ(buffers.back().bytes.size(), MiB);
        std::memset(buffers.back().bytes.data(), 1, buffers.back().bytes.size());
    }

    EXPECT_EQ(std::count_if(buffers.begin(), buffers.end(), [&](const auto& b) { return IsShared(pool, b); }), 10);
    EXPECT_EQ(pool.HeapFallbackCount(), 2u);
    EXPECT_LE(pool.MappedSize(), 10 * MiB);

    buffers.clear();
    EXPECT_TRUE(IsShared(pool, pool.Allocate(MiB)));
}

TEST_F(Test_ShmPayloadPool, small_payload_is_on_the_heap)
{
    ShmPayloadPool pool{MiB};
    const auto buffer = pool.Allocate(ShmPayloadPool::MinimumSharedSize - 1);

    EXPECT_EQ(buffer.bytes.size(), ShmPayloadPool::MinimumSharedSize - 1);
    EXPECT_FALSE(IsShared(pool, buffer));
    EXPECT_EQ(pool.HeapFallbackCount(), 0u) << "this is intended";
}

TEST_F(Test_ShmPayloadPool, payload_larger_than_the_limit_is_on_the_heap)
{
    ShmPayloadPool pool{MiB};
    const auto buffer = pool.Allocate(MiB + 1);

    EXPECT_EQ(buffer.bytes.size(), MiB + 1);
    EXPECT_FALSE(IsShared(pool, buffer));
    EXPECT_EQ(pool.MappedSize(), 0u);
}

TEST_F(Test_ShmPayloadPool, unused_segments_make_space_for_other_sizes)
{
    ShmPayloadPool pool{4 * MiB};
    EXPECT_TRUE(IsShared(pool, pool.Allocate(3000)));
    EXPECT_TRUE(IsShared(pool, pool.Allocate(2 * MiB)));
    EXPECT_TRUE(IsShared(pool, pool.Allocate(3000)));
    EXPECT_LE(pool.MappedSize(), 4 * MiB);
}

TEST_F(Test_ShmPayloadPool, payloads_outlive_the_pool)
{
    PayloadBuffer buffer;
    {
        ShmPayloadPool pool{16 * MiB};
        buffer = pool.Allocate(5000);
        ASSERT_TRUE(IsShared(pool, buffer));
    }
    std::memset(buffer.bytes.data(), 1, buffer.bytes.size());
    EXPECT_EQ(buffer.bytes[4999], 1);
}

TEST_F(Test_ShmPayloadPool, retired_segment_is_not_reused)
{
    ShmPayloadPool pool{16 * MiB};
    auto buffer = pool.Allocate(5000);
    const auto location = pool.Locate(buffer.bytes);
    ASSERT_TRUE(location.has_value());

    const auto version = pool.Version();
    pool.Retire(location->segmentId);
    EXPECT_NE(pool.Version(), version);
    pool.Retire(location->segmentId);

    EXPECT_FALSE(IsShared(pool, buffer)) << "must not be sent as shared memory anymore";
    std::memset(buffer.bytes.data(), 1, buffer.bytes.size());

    const auto other = pool.Allocate(5000);
    ASSERT_TRUE(IsShared(pool, other));
    EXPECT_NE(pool.Locate(other.bytes)->segmentId, location->segmentId);

    const auto mappedSize = pool.MappedSize();
    buffer = {};
    EXPECT_LT(pool.MappedSize(), mappedSize) << "the memory is freed with its last payload";
}

struct Holder : IShmPayloadHolder
{
    void ReleaseReturnedPayloads() override
    {
        ++calls;
        payloads.clear();
    }

    std::vector<PayloadBuffer> payloads;
    int calls{0};
};

TEST_F(Test_ShmPayloadPool, returned_payloads_are_collected_before_the_pool_grows)
{
    ShmPayloadPool pool{16 * MiB};
    const auto holder = std::make_shared<Holder>();
    pool.AddHolder(holder);

    holder->payloads.push_back(pool.Allocate(2 * MiB));
    holder->payloads.push_back(pool.Allocate(2 * MiB));
    const auto mappedSize = pool.MappedSize();
    const auto calls = holder->calls;

    const auto buffer = pool.Allocate(2 * MiB);
    EXPECT_TRUE(IsShared(pool, buffer));
    EXPECT_EQ(holder->calls, calls + 1);
    EXPECT_EQ(pool.MappedSize(), mappedSize);
}

TEST_F(Test_ShmPayloadPool, threads_never_share_a_payload)
{
    ShmPayloadPool pool{8 * MiB};
    std::atomic<size_t> errors{0};
    std::vector<std::thread> threads;
    for (uint8_t id = 1; id <= 4; ++id)
    {
        threads.emplace_back([&pool, &errors, id] {
            std::vector<PayloadBuffer> buffers(8);
            for (size_t i = 0; i < 20'000; ++i)
            {
                auto& buffer = buffers[(i * 7) % buffers.size()];
                if (std::any_of(buffer.bytes.begin(), buffer.bytes.end(), [id](auto byte) { return byte != id; }))
                {
                    ++errors;
                }
                buffer = {};
                buffer = pool.Allocate(1100 + (i % 5) * 1000);
                std::memset(buffer.bytes.data(), id, buffer.bytes.size());
            }
        });
    }
    for (auto& thread : threads)
    {
        thread.join();
    }
    EXPECT_EQ(errors, 0u);
}

TEST_F(Test_ShmPayloadPool, segments_can_be_retired_while_other_threads_allocate)
{
    // happens if a participant leaves while this one sends
    ShmPayloadPool sharedPool{16 * 1024 * 1024};
    std::atomic<bool> stop{false};
    std::vector<std::thread> threads;
    for (int i = 0; i < 2; ++i)
    {
        threads.emplace_back([&] {
            while (!stop)
            {
                auto buffer = sharedPool.Allocate(4096);
                std::memset(buffer.bytes.data(), 1, buffer.bytes.size());
            }
        });
    }

    for (int i = 0; i < 300; ++i)
    {
        for (const auto& segment : sharedPool.Segments())
        {
            sharedPool.Retire(segment.id);
        }
        std::this_thread::yield();
    }
    stop = true;
    for (auto& thread : threads)
    {
        thread.join();
    }
}

} // namespace
