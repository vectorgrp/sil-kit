// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "gtest/gtest.h"

#include <algorithm>
#include <string>
#include <utility>

#include "silkit/participant/exception.hpp"

#include "core/vasio/shm/SharedMemorySegment.hpp"

#if defined(__linux__)
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {

using namespace VSilKit;
using Access = SharedMemorySegment::Access;

struct Test_SharedMemorySegment : testing::Test
{
    void SetUp() override
    {
        if (!SharedMemorySegment::IsSupported())
        {
            GTEST_SKIP() << "shared memory is not supported on this platform";
        }
    }
};

TEST_F(Test_SharedMemorySegment, new_segment_is_zero_and_has_the_requested_size)
{
    const auto segment = SharedMemorySegment::Create(100'000);

    ASSERT_EQ(segment.Size(), 100'000u);
    EXPECT_TRUE(std::all_of(segment.Data(), segment.Data() + segment.Size(), [](auto byte) { return byte == 0; }));
}

TEST_F(Test_SharedMemorySegment, both_sides_see_the_same_bytes)
{
    const auto created = SharedMemorySegment::Create(8192);
    const auto writable = SharedMemorySegment::Open(created.Name(), 8192, Access::ReadWrite);
    const auto readable = SharedMemorySegment::Open(created.Name(), 8192, Access::ReadOnly);

    created.Data()[0] = 1;
    writable.Data()[8191] = 2;

    EXPECT_NE(created.Data(), writable.Data());
    EXPECT_EQ(writable.Data()[0], 1);
    EXPECT_EQ(created.Data()[8191], 2);
    EXPECT_EQ(readable.Data()[0], 1);
    EXPECT_EQ(readable.Data()[8191], 2);
}

TEST_F(Test_SharedMemorySegment, names_are_unique)
{
    const auto first = SharedMemorySegment::Create(1);
    const auto second = SharedMemorySegment::Create(1);

    EXPECT_NE(first.Name(), second.Name());
}

TEST_F(Test_SharedMemorySegment, opening_more_than_the_size_fails)
{
    const auto segment = SharedMemorySegment::Create(4096);

    // NB: sizes are rounded up to whole pages, which are at most 64 KiB
    EXPECT_THROW(SharedMemorySegment::Open(segment.Name(), 1024 * 1024, Access::ReadOnly), SilKit::SilKitError);
}

TEST_F(Test_SharedMemorySegment, opening_an_unknown_or_foreign_name_fails)
{
    EXPECT_THROW(SharedMemorySegment::Open("silkit_00000000000000000000", 1, Access::ReadOnly), SilKit::SilKitError);
    EXPECT_THROW(SharedMemorySegment::Open("", 1, Access::ReadOnly), SilKit::SilKitError);
    EXPECT_THROW(SharedMemorySegment::Open("other", 1, Access::ReadOnly), SilKit::SilKitError);
    EXPECT_THROW(SharedMemorySegment::Open("silkit_/../../../etc/passwd", 1, Access::ReadOnly), SilKit::SilKitError);
}

TEST_F(Test_SharedMemorySegment, unlinked_segment_stays_mapped_but_cannot_be_opened)
{
    auto created = SharedMemorySegment::Create(4096);
    const auto name = created.Name();
#if !defined(_WIN32)
    // NB: on Windows, the name exists until all views are closed
    const auto opened = SharedMemorySegment::Open(name, 4096, Access::ReadOnly);
#endif

    created.Unlink();
    created.Data()[0] = 1;

#if !defined(_WIN32)
    EXPECT_EQ(opened.Data()[0], 1);
#endif
    EXPECT_THROW(SharedMemorySegment::Open(name, 4096, Access::ReadOnly), SilKit::SilKitError);
}

TEST_F(Test_SharedMemorySegment, mapping_outlives_the_creator)
{
    SharedMemorySegment opened;
    {
        const auto created = SharedMemorySegment::Create(4096);
        created.Data()[17] = 42;
        opened = SharedMemorySegment::Open(created.Name(), 4096, Access::ReadOnly);
    }
    EXPECT_EQ(opened.Data()[17], 42);
}

TEST_F(Test_SharedMemorySegment, assignment_releases_the_old_segment)
{
    auto segment = SharedMemorySegment::Create(4096);
    const auto oldName = segment.Name();

    segment = SharedMemorySegment::Create(4096);

    EXPECT_THROW(SharedMemorySegment::Open(oldName, 4096, Access::ReadOnly), SilKit::SilKitError);
    EXPECT_NO_THROW(SharedMemorySegment::Open(segment.Name(), 4096, Access::ReadOnly));
}

TEST_F(Test_SharedMemorySegment, impossible_size_fails)
{
    EXPECT_THROW(SharedMemorySegment::Create(0), SilKit::SilKitError);
    EXPECT_THROW(SharedMemorySegment::Create(SIZE_MAX - 0xffff), SilKit::SilKitError);
}

#if defined(__linux__)

TEST_F(Test_SharedMemorySegment, segments_of_a_crashed_process_are_removed)
{
    int channel[2];
    ASSERT_EQ(pipe(channel), 0);

    const auto child = fork();
    ASSERT_GE(child, 0);
    if (child == 0)
    {
        try
        {
            const auto segment = SharedMemorySegment::Create(4096);
            const auto written = write(channel[1], segment.Name().data(), segment.Name().size());
            _exit(written > 0 ? 0 : 1); // without calling the destructor
        }
        catch (...)
        {
            _exit(1);
        }
    }

    int status{0};
    ASSERT_EQ(waitpid(child, &status, 0), child);
    ASSERT_EQ(status, 0);
    char buffer[64];
    const auto size = read(channel[0], buffer, sizeof(buffer));
    close(channel[0]);
    close(channel[1]);
    ASSERT_GT(size, 0);
    const std::string staleName(buffer, static_cast<size_t>(size));
    ASSERT_NO_THROW(SharedMemorySegment::Open(staleName, 4096, Access::ReadOnly));

    const auto used = SharedMemorySegment::Create(4096);
    // NB: do not check the number, because other tests may run at the same time
    SharedMemorySegment::RemoveStaleSegments();

    EXPECT_THROW(SharedMemorySegment::Open(staleName, 4096, Access::ReadOnly), SilKit::SilKitError);
    EXPECT_NO_THROW(SharedMemorySegment::Open(used.Name(), 4096, Access::ReadOnly));
}

#endif

} // namespace
