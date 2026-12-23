// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "gtest/gtest.h"

#include <condition_variable>
#include <cstring>
#include <mutex>
#include <numeric>
#include <random>
#include <thread>
#include <vector>

#include "core/vasio/shm/ShmQueues.hpp"

namespace {

using namespace VSilKit;
using ByteSpan = SilKit::Util::Span<const uint8_t>;
using Bytes = std::vector<uint8_t>;

struct RingMemory
{
    explicit RingMemory(uint32_t capacity)
        : words(capacity / sizeof(uint64_t))
    {
    }

    auto Data() -> uint8_t*
    {
        return reinterpret_cast<uint8_t*>(words.data());
    }

    auto Capacity() const -> uint32_t
    {
        return static_cast<uint32_t>(words.size() * sizeof(uint64_t));
    }

    //! \brief Overwrite a field of the first record: 0 is the kind, 1 is the size.
    void Corrupt(size_t field, uint32_t value)
    {
        std::memcpy(Data() + field * sizeof(uint32_t), &value, sizeof(value));
    }

    ShmRingControl control{};
    std::vector<uint64_t> words; // aligned like shared memory
};

struct Ring : RingMemory
{
    explicit Ring(uint32_t capacity)
        : RingMemory{capacity}
        , writer{&control, Data(), Capacity()}
        , reader{&control, Data(), Capacity()}
    {
    }

    auto Write(uint32_t kind, const Bytes& body) -> bool
    {
        return writer.TryWrite(kind, {ByteSpan{body}});
    }

    auto Read(uint32_t expectedKind) -> Bytes
    {
        const auto info = reader.Peek();
        if (!info.has_value())
        {
            ADD_FAILURE() << "the ring is empty";
            return {};
        }
        EXPECT_EQ(info->kind, expectedKind);
        Bytes body(info->size);
        reader.Read(SilKit::Util::Span<uint8_t>{body});
        return body;
    }

    ShmRingWriter writer;
    ShmRingReader reader;
};

auto MakeBytes(size_t size, uint8_t first) -> Bytes
{
    Bytes bytes(size);
    std::iota(bytes.begin(), bytes.end(), first);
    return bytes;
}

TEST(Test_ShmQueues, record_consists_of_all_parts)
{
    Ring ring{256};
    const Bytes prefix{1, 2, 3};
    const Bytes suffix{4};

    ASSERT_TRUE(ring.writer.TryWrite(7, {ByteSpan{prefix}, ByteSpan{}, ByteSpan{suffix}}));
    ASSERT_TRUE(ring.Write(8, {}));

    EXPECT_EQ(ring.Read(7), (Bytes{1, 2, 3, 4}));
    EXPECT_EQ(ring.Read(8), Bytes{});
    EXPECT_FALSE(ring.reader.Peek().has_value());
}

TEST(Test_ShmQueues, records_stay_intact_when_the_ring_wraps_around)
{
    Ring ring{256};
    for (uint32_t i = 0; i < 10'000; ++i)
    {
        const auto body = MakeBytes(i % (ShmRingWriter::MaximumBodySize(256) + 1), static_cast<uint8_t>(i));
        ASSERT_TRUE(ring.Write(i, body)) << i;
        ASSERT_EQ(ring.Read(i), body) << i;
    }
}

TEST(Test_ShmQueues, positions_wrap_around_at_32_bits)
{
    // NB: large records reach this within a moment
    constexpr uint32_t capacity = 1u << 20;
    Ring ring{capacity};
    const Bytes body(ShmRingWriter::MaximumBodySize(capacity), 1);

    for (uint32_t i = 0; i < 9000; ++i)
    {
        ASSERT_TRUE(ring.Write(i, body)) << i;
        const auto info = ring.reader.Peek();
        ASSERT_TRUE(info.has_value());
        ASSERT_EQ(info->kind, i);
        ASSERT_EQ(ring.Read(i).size(), body.size());
    }
}

TEST(Test_ShmQueues, full_ring_accepts_a_record_after_reading)
{
    Ring ring{256};
    const auto body = MakeBytes(24, 1);

    uint32_t written{0};
    while (ring.Write(written, body))
    {
        ++written;
    }
    EXPECT_EQ(written, 256u / 32u);

    EXPECT_EQ(ring.Read(0), body);
    EXPECT_TRUE(ring.Write(written, body));
    for (uint32_t i = 1; i <= written; ++i)
    {
        EXPECT_EQ(ring.Read(i), body);
    }
}

TEST(Test_ShmQueues, reader_is_woken_up_only_if_it_sleeps)
{
    Ring ring{256};

    ASSERT_TRUE(ring.Write(1, {}));
    EXPECT_FALSE(ring.writer.ConsumeReaderSleeps());

    EXPECT_FALSE(ring.reader.PrepareToSleep()) << "there is a record";
    ring.Read(1);
    EXPECT_TRUE(ring.reader.PrepareToSleep());

    ASSERT_TRUE(ring.Write(2, {}));
    EXPECT_TRUE(ring.writer.ConsumeReaderSleeps());
    EXPECT_FALSE(ring.writer.ConsumeReaderSleeps()) << "one doorbell is enough";
}

TEST(Test_ShmQueues, nobody_is_woken_up_without_news)
{
    Ring ring{256};

    EXPECT_TRUE(ring.reader.PrepareToSleep());
    EXPECT_FALSE(ring.writer.ReaderSleeps());
    EXPECT_FALSE(ring.writer.ConsumeReaderSleeps());

    ASSERT_TRUE(ring.Write(1, MakeBytes(100, 0)));
    EXPECT_TRUE(ring.writer.ReaderSleeps());
    EXPECT_TRUE(ring.writer.ConsumeReaderSleeps());

    ASSERT_TRUE(ring.Write(2, MakeBytes(100, 0)));
    ASSERT_FALSE(ring.Write(3, MakeBytes(100, 0)));
    EXPECT_FALSE(ring.reader.WriterSleeps());
    EXPECT_FALSE(ring.reader.ConsumeWriterSleeps());
    ring.Read(1);
    EXPECT_TRUE(ring.reader.WriterSleeps());
    EXPECT_TRUE(ring.reader.ConsumeWriterSleeps());
}

TEST(Test_ShmQueues, writer_is_woken_up_only_if_it_waits_for_space)
{
    Ring ring{256};

    ASSERT_TRUE(ring.Write(1, MakeBytes(100, 0)));
    ASSERT_TRUE(ring.Write(2, MakeBytes(100, 0)));
    EXPECT_FALSE(ring.reader.ConsumeWriterSleeps());

    ASSERT_FALSE(ring.Write(3, MakeBytes(100, 0)));
    ring.Read(1);
    EXPECT_TRUE(ring.reader.ConsumeWriterSleeps());
    EXPECT_FALSE(ring.reader.ConsumeWriterSleeps());
}

TEST(Test_ShmQueues, invalid_records_are_rejected)
{
    for (const uint32_t size : {17u, 249u, 256u, 0x7fffffffu, 0xfffffff0u, 0xffffffffu})
    {
        Ring ring{256};
        ASSERT_TRUE(ring.Write(1, MakeBytes(16, 0)));
        ring.Corrupt(1, size);
        EXPECT_THROW(ring.reader.Peek(), ShmProtocolError) << size;
    }
}

TEST(Test_ShmQueues, record_must_not_exceed_the_end_of_the_ring)
{
    Ring ring{256};
    ASSERT_TRUE(ring.Write(1, MakeBytes(120, 0)));
    ring.Read(1);
    ASSERT_TRUE(ring.Write(2, MakeBytes(112, 0)));
    ring.Read(2);

    // 8 bytes are left, but the writer claims that there is a record of 16 bytes
    ring.control.head.value = ring.control.head.value + 16;
    const uint32_t header[]{3, 8};
    std::memcpy(ring.Data() + 248, header, sizeof(header));

    EXPECT_THROW(ring.reader.Peek(), ShmProtocolError);
}

TEST(Test_ShmQueues, invalid_positions_are_rejected)
{
    for (const uint32_t head : {4u, 264u, 0xfffffff8u})
    {
        Ring ring{256};
        ring.control.head.value = head;
        EXPECT_THROW(ring.reader.Peek(), ShmProtocolError) << head;
    }

    for (const uint32_t tail : {240u, 0xfffffff8u})
    {
        Ring ring{256};
        ASSERT_TRUE(ring.Write(1, MakeBytes(100, 0)));
        ASSERT_TRUE(ring.Write(1, MakeBytes(100, 0)));
        ring.control.tail.value = tail;
        EXPECT_THROW(ring.Write(1, MakeBytes(100, 0)), ShmProtocolError) << tail;
    }
}

TEST(Test_ShmQueues, random_bytes_never_cause_an_invalid_access)
{
    std::mt19937 random{1};
    for (int round = 0; round < 20'000; ++round)
    {
        Ring ring{256};
        for (auto& word : ring.words)
        {
            // small values are more likely to be accepted
            const uint64_t low = random() % ((round % 2 == 0) ? 64 : 0xffffffffu);
            word = (low << 32) | (random() % 8 == 0 ? 0xffffffffu : random());
        }
        ring.control.head.value = (random() % 33) * 8;

        try
        {
            while (const auto info = ring.reader.Peek())
            {
                ASSERT_LE(info->size, 248u);
                Bytes body(info->size);
                ring.reader.Read(SilKit::Util::Span<uint8_t>{body});
            }
        }
        catch (const ShmProtocolError&)
        {
        }
    }
}

//! \brief Counts, like the bytes in a socket do.
struct Doorbell
{
    void Ring()
    {
        std::lock_guard<std::mutex> lock{mutex};
        ++count;
        condition.notify_one();
    }

    auto Wait() -> bool
    {
        std::unique_lock<std::mutex> lock{mutex};
        if (!condition.wait_for(lock, std::chrono::seconds{20}, [this] { return count > 0; }))
        {
            return false;
        }
        count = 0;
        return true;
    }

    std::mutex mutex;
    std::condition_variable condition;
    size_t count{0};
};

TEST(Test_ShmQueues, no_wake_up_is_lost)
{
    constexpr uint32_t numberOfRecords = 300'000;
    // small, so that both sides have to sleep often
    Ring ring{256};
    Doorbell recordAvailable;
    Doorbell spaceAvailable;
    bool writerTimedOut{false};

    std::thread writerThread{[&] {
        for (uint32_t i = 0; i < numberOfRecords; ++i)
        {
            const auto body = MakeBytes(i % 60, static_cast<uint8_t>(i));
            while (!ring.Write(i, body))
            {
                if (!spaceAvailable.Wait())
                {
                    writerTimedOut = true;
                    return;
                }
            }
            if (ring.writer.ConsumeReaderSleeps())
            {
                recordAvailable.Ring();
            }
        }
    }};

    uint32_t received{0};
    bool readerTimedOut{false};
    size_t invalidRecords{0};
    while (received < numberOfRecords && !readerTimedOut)
    {
        while (const auto info = ring.reader.Peek())
        {
            Bytes body(info->size);
            ring.reader.Read(SilKit::Util::Span<uint8_t>{body});
            if (info->kind != received || body != MakeBytes(received % 60, static_cast<uint8_t>(received)))
            {
                ++invalidRecords;
            }
            ++received;
            if (ring.reader.ConsumeWriterSleeps())
            {
                spaceAvailable.Ring();
            }
        }
        if (received < numberOfRecords && ring.reader.PrepareToSleep())
        {
            readerTimedOut = !recordAvailable.Wait();
        }
    }
    writerThread.join();

    EXPECT_FALSE(readerTimedOut);
    EXPECT_FALSE(writerTimedOut);
    EXPECT_EQ(received, numberOfRecords);
    EXPECT_EQ(invalidRecords, 0u);
}


struct IndexQueue
{
    ShmIndexQueueControl control{};
    std::vector<std::atomic<uint32_t>> entries = std::vector<std::atomic<uint32_t>>(8);
    ShmIndexQueueWriter writer{&control, entries.data(), 8};
    ShmIndexQueueReader reader{&control, entries.data(), 8};
};

TEST(Test_ShmQueues, index_queue_keeps_the_order_and_is_bounded)
{
    IndexQueue queue;
    EXPECT_FALSE(queue.reader.TryPop().has_value());

    uint32_t next{0};
    uint32_t expected{0};
    for (int round = 0; round < 10; ++round)
    {
        while (queue.writer.TryPush(next))
        {
            ++next;
        }
        ASSERT_EQ(next - expected, 8u);
        for (int i = 0; i < 5; ++i)
        {
            ASSERT_EQ(queue.reader.TryPop(), expected++);
        }
    }
}

TEST(Test_ShmQueues, index_queue_rejects_an_invalid_position)
{
    IndexQueue queue;
    queue.control.head.value = 9;
    EXPECT_THROW(queue.reader.TryPop(), ShmProtocolError);
}

} // namespace
