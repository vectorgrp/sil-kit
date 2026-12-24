// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "gtest/gtest.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <deque>
#include <numeric>
#include <optional>
#include <random>
#include <thread>
#include <vector>

#include "silkit/participant/exception.hpp"

#include "core/vasio/shm/ShmChannel.hpp"

namespace {

using namespace VSilKit;
using SharedBytes = ShmChannel::SharedBytes;
using SendResult = ShmChannel::SendResult;
using Bytes = std::vector<uint8_t>;

constexpr size_t MiB = 1024 * 1024;

auto MakeBytes(size_t size, uint8_t first) -> Bytes
{
    Bytes bytes(size);
    std::iota(bytes.begin(), bytes.end(), first);
    return bytes;
}

auto ToVector(const SharedBytes& bytes) -> Bytes
{
    const auto span = bytes.AsSpan();
    return {span.begin(), span.end()};
}

//! \brief One of the two processes.
struct Side
{
    std::shared_ptr<ShmPayloadPool> pool{std::make_shared<ShmPayloadPool>(32 * MiB)};
    SilKit::Core::ReceiveBlobPool blobPool{true};
    std::shared_ptr<ShmChannel> channel;

    auto Allocate(const Bytes& bytes) -> SharedBytes
    {
        auto buffer = pool->Allocate(bytes.size());
        std::copy(bytes.begin(), bytes.end(), buffer.bytes.data());
        return SharedBytes{std::move(buffer.owner), buffer.bytes};
    }

    auto Send(const Bytes& metadata, const SharedBytes& shared = {}, size_t sharedPos = 0,
              bool isPayload = true) -> SendResult
    {
        return channel->TrySend({metadata, shared, sharedPos, isPayload});
    }

    auto Receive() -> std::optional<ShmChannel::IncomingMessage>
    {
        auto message = channel->TryReceive(blobPool);
        if (message.has_value() && message->isInSocket)
        {
            channel->CountMessageFromSocket();
        }
        channel->SendPendingNotices();
        return message;
    }
};

struct Test_ShmChannel : testing::Test
{
    void SetUp() override
    {
        if (!SharedMemorySegment::IsSupported())
        {
            GTEST_SKIP() << "shared memory is not supported on this platform";
        }
        a.channel = ShmChannel::Create(a.pool);
        b.channel = ShmChannel::Open(a.channel->GetOffer(), b.pool);
        a.channel->Unlink();
    }

    //! \brief Allocate one payload of this size, and wait until the other side has mapped its segment.
    static void Prepare(Side& sender, Side& receiver, size_t size)
    {
        const auto payload = sender.Allocate(Bytes(size));
        sender.Send({1});
        ASSERT_TRUE(receiver.Receive().has_value());
        ASSERT_FALSE(sender.Receive().has_value());
    }

    Side a;
    Side b;
};

TEST_F(Test_ShmChannel, small_messages_arrive_in_both_directions)
{
    ASSERT_EQ(a.Send({1, 2, 3}), SendResult::Sent);
    ASSERT_EQ(a.Send({4}), SendResult::Sent);
    ASSERT_EQ(b.Send({5}), SendResult::Sent);

    EXPECT_EQ(ToVector(b.Receive()->metadata), (Bytes{1, 2, 3}));
    EXPECT_EQ(ToVector(b.Receive()->metadata), (Bytes{4}));
    EXPECT_FALSE(b.Receive().has_value());
    EXPECT_EQ(ToVector(a.Receive()->metadata), (Bytes{5}));
}

TEST_F(Test_ShmChannel, small_shared_bytes_are_put_in_place)
{
    ASSERT_EQ(a.Send({1, 2, 5}, SharedBytes{Bytes{3, 4}}, 2), SendResult::Sent);

    const auto message = b.Receive();
    ASSERT_TRUE(message.has_value());
    EXPECT_EQ(ToVector(message->metadata), (Bytes{1, 2, 3, 4, 5}));
    EXPECT_TRUE(message->payload.empty());
}

TEST_F(Test_ShmChannel, payload_is_not_copied)
{
    Prepare(a, b, MiB);
    const auto bytes = MakeBytes(MiB, 1);
    auto payload = a.Allocate(bytes);

    ASSERT_EQ(a.Send({7, 8, 9}, payload, 2), SendResult::Sent);
    EXPECT_EQ(a.channel->PayloadsInUseByReceiver(), 1u);

    auto message = b.Receive();
    ASSERT_TRUE(message.has_value());
    EXPECT_EQ(ToVector(message->metadata), (Bytes{7, 8, 9}));
    EXPECT_EQ(message->payloadPos, 2u);
    EXPECT_EQ(ToVector(message->payload), bytes);

    // the proof: a change is visible to the receiver
    const_cast<uint8_t*>(payload.AsSpan().data())[5] = 99;
    EXPECT_EQ(message->payload.AsSpan()[5], 99);

    message.reset();
    a.channel->ReleaseReturnedPayloads();
    EXPECT_EQ(a.channel->PayloadsInUseByReceiver(), 0u);
}

TEST_F(Test_ShmChannel, part_of_a_payload_can_be_sent)
{
    Prepare(a, b, 50'000);
    const auto bytes = MakeBytes(50'000, 1);
    ASSERT_EQ(a.Send({1}, a.Allocate(bytes).Subspan(100, 40'000), 0), SendResult::Sent);

    EXPECT_EQ(ToVector(b.Receive()->payload), Bytes(bytes.begin() + 100, bytes.begin() + 40'100));
}

TEST_F(Test_ShmChannel, first_payload_uses_the_socket_until_its_segment_is_mapped)
{
    const auto payload = a.Allocate(Bytes(MiB));

    EXPECT_EQ(a.Send({1}, payload, 1), SendResult::UseSocket);
    EXPECT_EQ(a.Send({2}, payload, 1), SendResult::UseSocket);
    EXPECT_TRUE(b.Receive()->isInSocket);
    EXPECT_TRUE(b.Receive()->isInSocket);
    EXPECT_FALSE(a.Receive().has_value());

    EXPECT_EQ(a.Send({3}, payload, 1), SendResult::Sent);
}

TEST_F(Test_ShmChannel, message_through_the_socket_keeps_its_place)
{
    ASSERT_EQ(a.Send({1}), SendResult::Sent);
    ASSERT_EQ(a.Send(Bytes(MiB)), SendResult::UseSocket);
    ASSERT_EQ(a.Send({2}), SendResult::Sent);

    EXPECT_FALSE(b.Receive()->isInSocket);
    EXPECT_TRUE(b.Receive()->isInSocket);
    EXPECT_EQ(ToVector(b.Receive()->metadata), Bytes{2});
}

TEST_F(Test_ShmChannel, direct_messages_are_only_sent_to_an_idle_receiver)
{
    EXPECT_FALSE(a.channel->TrySendDirectly(10)) << "does not sleep";
    ASSERT_TRUE(b.channel->PrepareToSleep());
    EXPECT_FALSE(a.channel->TrySendDirectly(ShmChannel::MaximumDirectSize + 1)) << "too large";
    EXPECT_TRUE(a.channel->TrySendDirectly(10));
    EXPECT_FALSE(a.channel->NeedsDoorbell());

    b.channel->StayAwake();
    EXPECT_FALSE(a.channel->TrySendDirectly(10)) << "does not sleep anymore";

    ASSERT_TRUE(b.channel->PrepareToSleep());
    ASSERT_EQ(a.Send({1}), SendResult::Sent);
    EXPECT_FALSE(a.channel->TrySendDirectly(10)) << "has something to read";
}

TEST_F(Test_ShmChannel, any_mix_of_ring_and_socket_stays_in_order)
{
    std::mt19937 random{4711};
    size_t directCount{0};
    size_t inOrderCount{0};
    std::deque<uint32_t> socket;
    uint32_t nextToSend{0};
    uint32_t nextToReceive{0};
    auto isWaiting = false;

    const auto expect = [&](uint32_t number) {
        ASSERT_EQ(number, nextToReceive);
        ++nextToReceive;
        ++inOrderCount;
    };
    // NB: the same steps as in VAsioPeer
    const auto readRing = [&](size_t maximum) {
        for (size_t i = 0; i < maximum && !isWaiting; ++i)
        {
            const auto message = b.channel->TryReceive(b.blobPool);
            if (!message.has_value())
            {
                b.channel->PrepareToSleep();
                return;
            }
            isWaiting = message->isInSocket;
            if (!isWaiting)
            {
                uint32_t number{0};
                std::memcpy(&number, message->metadata.AsSpan().data(), sizeof(number));
                expect(number);
            }
        }
    };

    for (int step = 0; step < 200'000 && !HasFatalFailure(); ++step)
    {
        switch (random() % 4)
        {
        case 0:
        case 1:
        {
            Bytes bytes(sizeof(nextToSend));
            std::memcpy(bytes.data(), &nextToSend, sizeof(nextToSend));
            const auto isLarge = random() % 4 == 0;
            if (random() % 2 == 0 && a.channel->TrySendDirectly(bytes.size()))
            {
                ++directCount;
                socket.push_back(nextToSend++);
                break;
            }
            const auto result = isLarge ? a.Send(Bytes(MiB)) : a.Send(bytes);
            if (result == SendResult::UseSocket)
            {
                socket.push_back(nextToSend);
            }
            nextToSend += result == SendResult::Full ? 0 : 1;
            break;
        }
        case 2:
            readRing(1 + random() % 5);
            break;
        case 3:
            if (!socket.empty())
            {
                if (!isWaiting)
                {
                    readRing(1'000'000);
                }
                isWaiting = false;
                b.channel->CountMessageFromSocket();
                expect(socket.front());
                socket.pop_front();
            }
            break;
        }
    }

    EXPECT_GT(directCount, 1000u);
    EXPECT_GT(inOrderCount, 50'000u);
}

TEST_F(Test_ShmChannel, large_payload_from_the_heap_is_copied_once)
{
    Prepare(a, b, MiB);
    const auto bytes = MakeBytes(MiB, 3);

    ASSERT_EQ(a.Send({1}, SharedBytes{bytes}, 1), SendResult::Sent);
    EXPECT_EQ(ToVector(b.Receive()->payload), bytes);
}

TEST_F(Test_ShmChannel, large_shared_bytes_that_are_no_payload_use_the_socket)
{
    Prepare(a, b, MiB);
    EXPECT_EQ(a.Send({1}, SharedBytes{Bytes(MiB)}, 1, false), SendResult::UseSocket);
}

TEST_F(Test_ShmChannel, retained_payload_survives_both_sides)
{
    Prepare(a, b, 50'000);
    const auto bytes = MakeBytes(50'000, 1);
    ASSERT_EQ(a.Send({1}, a.Allocate(bytes), 1), SendResult::Sent);
    const auto retained = b.Receive()->payload;

    a.channel.reset();
    a.pool.reset();
    b.channel.reset();
    b.pool.reset();

    EXPECT_EQ(ToVector(retained), bytes);
}

TEST_F(Test_ShmChannel, payload_of_a_departed_receiver_is_never_overwritten)
{
    Prepare(a, b, 50'000);
    const auto bytes = MakeBytes(50'000, 1);
    ASSERT_EQ(a.Send({1}, a.Allocate(bytes), 1), SendResult::Sent);
    const auto retained = b.Receive()->payload;

    a.channel.reset(); // the sender has lost the connection, but the receiver still reads
    for (int i = 0; i < 100; ++i)
    {
        a.Allocate(Bytes(50'000, 0xff));
    }

    EXPECT_EQ(ToVector(retained), bytes);
}

TEST_F(Test_ShmChannel, unread_messages_can_be_read_after_the_sender_has_left)
{
    Prepare(a, b, 50'000);
    const auto bytes = MakeBytes(50'000, 1);
    ASSERT_EQ(a.Send({1}, a.Allocate(bytes), 1), SendResult::Sent);
    a.channel.reset();
    a.pool.reset();

    EXPECT_EQ(ToVector(b.Receive()->payload), bytes);
}

TEST_F(Test_ShmChannel, hoarding_receiver_does_not_block_the_sender)
{
    Prepare(a, b, MiB);
    std::vector<SharedBytes> hoard;
    size_t sentThroughSocket{0};
    for (int i = 0; i < 100; ++i)
    {
        const auto result = a.Send({1}, a.Allocate(Bytes(MiB, static_cast<uint8_t>(i))), 1);
        ASSERT_NE(result, SendResult::Full);
        const auto message = b.Receive();
        a.Receive();
        ASSERT_TRUE(message.has_value());
        ASSERT_EQ(message->isInSocket, result == SendResult::UseSocket);
        if (message->isInSocket)
        {
            ++sentThroughSocket;
        }
        else
        {
            hoard.push_back(message->payload);
            ASSERT_EQ(hoard.back().AsSpan()[0], i);
        }
    }
    EXPECT_GE(sentThroughSocket, 68u);
    EXPECT_GE(hoard.size(), 20u);

    hoard.clear();
    EXPECT_EQ(a.Send({1}, a.Allocate(Bytes(MiB)), 1), SendResult::Sent);
}

TEST_F(Test_ShmChannel, number_of_lent_payloads_is_limited)
{
    Prepare(a, b, 50'000);
    const auto payload = a.Allocate(Bytes(50'000));
    std::vector<SharedBytes> hoard;

    SendResult result{};
    while ((result = a.Send({1}, payload, 1)) == SendResult::Sent)
    {
        hoard.push_back(b.Receive()->payload);
        ASSERT_LE(hoard.size(), 10'000u);
    }
    EXPECT_EQ(result, SendResult::UseSocket);
}

TEST_F(Test_ShmChannel, unused_segments_are_unmapped_by_the_receiver)
{
    // every one of them requires that the one for the previous size is removed
    for (int i = 0; i < 20; ++i)
    {
        Prepare(a, b, (12 + static_cast<size_t>(i % 2)) * MiB);
        EXPECT_LE(b.channel->MappedSegmentCount(), 2u);
    }
}

TEST_F(Test_ShmChannel, full_ring_reports_full_and_needs_a_doorbell)
{
    ASSERT_FALSE(a.channel->ConsumeNeedsDoorbell());
    const Bytes metadata(1000);
    size_t count{0};
    while (a.Send(metadata) == SendResult::Sent)
    {
        ++count;
        ASSERT_LT(count, 1000u);
    }

    ASSERT_TRUE(b.Receive().has_value());
    EXPECT_TRUE(b.channel->ConsumeNeedsDoorbell()) << "the sender waits";
    EXPECT_EQ(a.Send(metadata), SendResult::Sent);
    EXPECT_FALSE(a.channel->ConsumeNeedsDoorbell()) << "the receiver is not asleep";
}

TEST_F(Test_ShmChannel, lent_payload_is_taken_back_if_the_ring_is_full)
{
    Prepare(a, b, 50'000);
    const auto payload = a.Allocate(Bytes(50'000));
    while (a.Send(Bytes(1000)) == SendResult::Sent)
    {
    }
    while (a.Send({}) == SendResult::Sent)
    {
    }
    ASSERT_EQ(a.Send({1}, payload, 1), SendResult::Full);
    EXPECT_EQ(a.channel->PayloadsInUseByReceiver(), 0u);
}

TEST_F(Test_ShmChannel, sleeping_receiver_needs_a_doorbell)
{
    ASSERT_TRUE(b.channel->PrepareToSleep());
    ASSERT_EQ(a.Send({1}), SendResult::Sent);
    EXPECT_TRUE(a.channel->ConsumeNeedsDoorbell());
    EXPECT_FALSE(a.channel->ConsumeNeedsDoorbell());
}

TEST_F(Test_ShmChannel, idle_sides_do_not_wake_up_each_other)
{
    ASSERT_TRUE(a.channel->PrepareToSleep());
    ASSERT_TRUE(b.channel->PrepareToSleep());

    EXPECT_FALSE(a.channel->NeedsDoorbell());
    EXPECT_FALSE(b.channel->NeedsDoorbell());

    // A receiver that was woken up and has nothing to say must not answer with a doorbell.
    ASSERT_EQ(a.Send({1}), SendResult::Sent);
    EXPECT_TRUE(a.channel->NeedsDoorbell());
    EXPECT_TRUE(a.channel->ConsumeNeedsDoorbell());
    ASSERT_TRUE(b.Receive().has_value());
    EXPECT_FALSE(b.channel->NeedsDoorbell());
}

TEST_F(Test_ShmChannel, invalid_offers_are_rejected)
{
    auto offer = a.channel->GetOffer();
    EXPECT_THROW(ShmChannel::Open(offer, b.pool), SilKit::SilKitError) << "already unlinked";

    const auto other = ShmChannel::Create(a.pool);

    offer = other->GetOffer();
    offer.layoutVersion += 1;
    EXPECT_THROW(ShmChannel::Open(offer, b.pool), SilKit::SilKitError);

    offer = other->GetOffer();
    offer.nonce[0] ^= 1;
    EXPECT_THROW(ShmChannel::Open(offer, b.pool), SilKit::SilKitError);

    // not a channel, and too small
    a.Allocate(Bytes(2000));
    offer = other->GetOffer();
    offer.segmentName = a.pool->Segments().at(0).name;
    EXPECT_THROW(ShmChannel::Open(offer, b.pool), SilKit::SilKitError);
}

//! \brief Writes to the ring like a process that does not follow the protocol.
struct Test_ShmChannelMalicious : Test_ShmChannel
{
    void SetUp() override
    {
        Test_ShmChannel::SetUp();
        if (IsSkipped())
        {
            return;
        }
        // NB: this is the layout of the creator's direction, see ShmChannel.cpp
        other = ShmChannel::Create(a.pool);
        victim = ShmChannel::Open(other->GetOffer(), b.pool);
        memory = SharedMemorySegment::Open(other->GetOffer().segmentName, 64 + 384 + 4 * 4096 + 128 * 1024,
                                           SharedMemorySegment::Access::ReadWrite);
        auto* control = reinterpret_cast<ShmRingControl*>(memory.Data() + 64);
        writer = std::make_unique<ShmRingWriter>(control, memory.Data() + 64 + 384 + 4 * 4096, 128 * 1024);
    }

    void Write(uint32_t kind, const Bytes& body)
    {
        ASSERT_TRUE(writer->TryWrite(kind, {SilKit::Util::Span<const uint8_t>{body}}));
    }

    //! \brief Offers segment 0, as the pool of a would do.
    void OfferSegment()
    {
        a.Allocate(Bytes(2000));
        const auto segment = a.pool->Segments().at(0);
        Bytes body(16 + segment.name.size());
        std::memcpy(body.data(), &segment.size, 8);
        std::copy(segment.name.begin(), segment.name.end(), body.begin() + 16);
        Write(4, body);
        size = segment.size;
        ASSERT_FALSE(victim->TryReceive(b.blobPool).has_value());
        ASSERT_EQ(victim->MappedSegmentCount(), 1u);
    }

    static auto Reference(uint64_t offset, uint64_t length, uint32_t segment, uint32_t slot, uint32_t pos) -> Bytes
    {
        Bytes body(32 + 4);
        std::memcpy(body.data(), &offset, 8);
        std::memcpy(body.data() + 8, &length, 8);
        std::memcpy(body.data() + 16, &segment, 4);
        std::memcpy(body.data() + 20, &slot, 4);
        std::memcpy(body.data() + 24, &pos, 4);
        return body;
    }

    std::shared_ptr<ShmChannel> other;
    std::shared_ptr<ShmChannel> victim;
    SharedMemorySegment memory;
    std::unique_ptr<ShmRingWriter> writer;
    uint64_t size{0};
};

TEST_F(Test_ShmChannelMalicious, valid_reference_is_accepted)
{
    OfferSegment();
    Write(2, Reference(size - 10, 10, 0, 0, 4));
    EXPECT_EQ(victim->TryReceive(b.blobPool)->payload.size(), 10u);
}

TEST_F(Test_ShmChannelMalicious, reference_outside_of_the_segment_is_rejected)
{
    OfferSegment();
    const std::vector<Bytes> references{
        Reference(size - 10, 11, 0, 0, 0), Reference(size + 1, 1, 0, 0, 0),
        Reference(0, size + 1, 0, 0, 0),   Reference(UINT64_MAX, 2, 0, 0, 0),
        Reference(2, UINT64_MAX, 0, 0, 0), Reference(0, 10, 1, 0, 0),
        Reference(0, 10, 0, 4096, 0),      Reference(0, 10, 0, 0, 5),
        Reference(0, 0, 0, 0, 0),          Bytes(31),
    };
    for (const auto& reference : references)
    {
        Write(2, reference);
        EXPECT_THROW(victim->TryReceive(b.blobPool), ShmProtocolError);
    }
}

TEST_F(Test_ShmChannelMalicious, invalid_records_are_rejected)
{
    for (const auto& [kind, body] : std::vector<std::pair<uint32_t, Bytes>>{
             {0, Bytes(16)}, {99, Bytes(16)}, {3, Bytes(1)}, {4, Bytes(15)}, {5, {}}, {7, Bytes(3)}})
    {
        Write(kind, body);
        EXPECT_THROW(victim->TryReceive(b.blobPool), ShmProtocolError) << kind;
    }
}

TEST_F(Test_ShmChannelMalicious, random_data_never_leads_outside_of_the_shared_memory)
{
    // NB: the errors that this may cause are mostly found by the address sanitizer
    std::mt19937 random{4711};
    size_t protocolErrors{0};
    for (int round = 0; round < 300; ++round)
    {
        SetUp();
        OfferSegment();
        std::vector<ShmChannel::IncomingMessage> held;
        size_t sum{0};
        try
        {
            for (int step = 0; step < 100; ++step)
            {
                switch (random() % 8)
                {
                case 0:
                {
                    Bytes body(random() % 60);
                    std::generate(body.begin(), body.end(), [&] { return static_cast<uint8_t>(random()); });
                    writer->TryWrite(random() % 9, {SilKit::Util::Span<const uint8_t>{body}});
                    break;
                }
                case 1:
                case 2:
                    writer->TryWrite(
                        2, {SilKit::Util::Span<const uint8_t>{
                               Reference(random() % (size + 10), random() % 5000, 0, random() % 4100, random() % 6)}});
                    break;
                case 3:
                {
                    // anywhere, but often in the positions and flags at the start
                    const auto end = memory.Size() - sizeof(uint32_t);
                    const auto offset = 64 + random() % (random() % 2 == 0 ? 384 : end - 64);
                    const auto value = static_cast<uint32_t>(random() % 2 == 0 ? random() : random() % 100);
                    if (random() % 10 == 0)
                    {
                        std::memcpy(memory.Data() + offset, &value, sizeof(value));
                    }
                    break;
                }
                case 4:
                case 5:
                    if (auto message = victim->TryReceive(b.blobPool))
                    {
                        if (message->isInSocket)
                        {
                            victim->CountMessageFromSocket();
                        }
                        for (const auto bytes : {message->metadata.AsSpan(), message->payload.AsSpan()})
                        {
                            sum = std::accumulate(bytes.begin(), bytes.end(), sum);
                        }
                        ASSERT_LE(message->payloadPos, message->metadata.size());
                        held.push_back(std::move(*message));
                    }
                    break;
                case 6:
                    victim->TrySend({Bytes(4), b.Allocate(Bytes(2000)), 4, true});
                    victim->ReleaseReturnedPayloads();
                    break;
                case 7:
                    held.clear();
                    victim->SendPendingNotices();
                    victim->PrepareToSleep();
                    victim->ConsumeNeedsDoorbell();
                    break;
                }
            }
        }
        catch (const ShmProtocolError&)
        {
            ++protocolErrors;
        }
    }
    EXPECT_GT(protocolErrors, 100u);
}

TEST_F(Test_ShmChannelMalicious, segment_that_cannot_be_opened_is_no_error)
{
    Bytes body(16);
    body[0] = 1;
    const std::string name{"silkit_../../etc/passwd"};
    body.insert(body.end(), name.begin(), name.end());
    Write(4, body);

    EXPECT_FALSE(victim->TryReceive(b.blobPool).has_value());
    EXPECT_EQ(victim->MappedSegmentCount(), 0u);
}

TEST_F(Test_ShmChannelMalicious, returning_a_payload_that_was_not_lent_fails_on_the_thread_of_the_channel)
{
    // NB: the victim is the sender of the payloads here, whose direction follows the one of the creator
    const auto offset = 64 + 384 + 4 * 4096 + 128 * 1024 + 256;
    const auto whole = SharedMemorySegment::Open(other->GetOffer().segmentName, offset + 128 + 4 * 4096,
                                                 SharedMemorySegment::Access::ReadWrite);
    ShmIndexQueueWriter returned{reinterpret_cast<ShmIndexQueueControl*>(whole.Data() + offset),
                                 reinterpret_cast<std::atomic<uint32_t>*>(whole.Data() + offset + 128), 4096};
    ASSERT_TRUE(returned.TryPush(12345678));

    victim->ReleaseReturnedPayloads(); // must not throw, may be any thread

    const SharedBytes nothing;
    EXPECT_THROW(victim->TrySend({Bytes{1}, nothing, 0, false}), ShmProtocolError);
}

TEST_F(Test_ShmChannel, payloads_stay_intact_under_load)
{
    // The receiver releases on another thread, while the sender allocates on another thread than it sends.
    constexpr uint32_t count = 20'000;
    std::atomic<bool> stop{false};

    std::thread allocating{[&] {
        while (!stop)
        {
            auto buffer = a.pool->Allocate(20'000);
            std::memset(buffer.bytes.data(), 0xee, buffer.bytes.size());
        }
    }};

    std::mutex mutex;
    std::vector<SharedBytes> toRelease;
    size_t errors{0};
    std::thread releasing{[&] {
        while (!stop)
        {
            std::vector<SharedBytes> payloads;
            {
                std::lock_guard<std::mutex> lock{mutex};
                payloads.swap(toRelease);
            }
            for (const auto& payload : payloads)
            {
                const auto span = payload.AsSpan();
                if (std::any_of(span.begin(), span.end(), [&](auto byte) { return byte != span[0]; }))
                {
                    ++errors;
                }
            }
        }
    }};

    std::atomic<uint32_t> received{0};
    size_t receivedByReference{0};
    std::thread receiving{[&] {
        while (received < count)
        {
            auto message = b.Receive();
            if (!message.has_value())
            {
                std::this_thread::yield();
                continue;
            }
            if (!message->payload.empty())
            {
                ++receivedByReference;
                std::lock_guard<std::mutex> lock{mutex};
                toRelease.push_back(std::move(message->payload));
            }
            ++received;
        }
    }};

    for (uint32_t i = 0; i < count; ++i)
    {
        const auto payload = a.Allocate(Bytes(20'000, static_cast<uint8_t>(i % 200)));
        while (a.Send({1}, payload, 1) == SendResult::Full)
        {
            std::this_thread::yield();
        }
        a.Receive();
    }
    receiving.join();
    stop = true;
    allocating.join();
    releasing.join();

    EXPECT_EQ(errors, 0u);
    // NB: how many depends on the load of the machine, the others were sent through the socket
    EXPECT_GT(receivedByReference, 0u);
}

} // namespace
