// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "core/vasio/VAsioPeer.hpp"

#include <algorithm>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
#include <random>
#include <vector>

#include "core/internal/OrchestrationDatatypes.hpp"
#include "core/vasio/PeerMetrics.hpp"
#include "core/vasio/ReceiveBlobPool.hpp"
#include "core/vasio/SharedSerializedMessage.hpp"
#include "core/vasio/io/mock/MockIoContext.hpp"
#include "core/vasio/shm/SharedMemorySegment.hpp"
#include "core/vasio/shm/ShmPayloadPool.hpp"
#include "core/vasio/io/mock/MockRawByteStream.hpp"
#include "core/vasio/io/mock/MockTimer.hpp"
#include "services/logging/MockLogger.hpp"
#include "wire/pubsub/WireDataMessages.hpp"
#include "wire/rpc/WireRpcMessages.hpp"

#include "gtest/gtest.h"
#include "gmock/gmock.h"

namespace {

using namespace SilKit::Core;
using SilKit::Services::PubSub::WireDataMessageEvent;
using SilKit::Util::ToStdVector;
using testing::_;
using testing::NiceMock;

const EndpointAddress From{7, 9};

//! Non-uniform, so that shifted, duplicated or skipped bytes are detected.
auto MakePayload(size_t size, uint8_t seed) -> std::vector<uint8_t>
{
    std::vector<uint8_t> payload(size);
    for (size_t i = 0; i < size; ++i)
    {
        payload[i] = static_cast<uint8_t>(i * 31 + seed);
    }
    return payload;
}

auto MakeEvent(size_t payloadSize, uint8_t seed) -> WireDataMessageEvent
{
    return WireDataMessageEvent{std::chrono::nanoseconds{seed}, MakePayload(payloadSize, seed)};
}

template <typename MsgT>
auto Reference(const MsgT& msg, EndpointId remoteIdx) -> std::vector<uint8_t>
{
    return SerializedMessage{msg, From, remoteIdx}.ReleaseStorage();
}

auto Concat(std::initializer_list<std::vector<uint8_t>> parts) -> std::vector<uint8_t>
{
    std::vector<uint8_t> result;
    for (const auto& part : parts)
    {
        result.insert(result.end(), part.begin(), part.end());
    }
    return result;
}

struct TestPeerListener : IVAsioPeerListener
{
    std::function<void(SerializedMessage&)> onData;

    void OnSocketData(IVAsioPeer*, SerializedMessage& message) override
    {
        if (onData)
        {
            onData(message);
        }
    }

    void OnPeerShutdown(IVAsioPeer*) override {}
};

//! A VAsioPeer on top of a mocked stream. Writes and reads complete only when the test says so.
class PeerUnderTest
{
public:
    explicit PeerUnderTest(bool useReceiveBlobPool = true, VAsioPeer::SharedMemoryOptions sharedMemoryOptions = {})
        : _pool{useReceiveBlobPool}
    {
        ON_CALL(_ioContext, Dispatch(_)).WillByDefault([](std::function<void()> function) { function(); });
        ON_CALL(_ioContext, Post(_)).WillByDefault([this](std::function<void()> function) {
            _posted.push_back(std::move(function));
        });
        ON_CALL(_ioContext, MakeTimer()).WillByDefault([]() -> std::unique_ptr<VSilKit::ITimer> {
            return std::make_unique<NiceMock<VSilKit::MockTimer>>();
        });

        auto stream = std::make_unique<NiceMock<VSilKit::MockRawByteStream>>();
        _stream = stream.get();
        _stream->localEndpoint = "local:///test";
        _stream->remoteEndpoint = "local:///test";
        ON_CALL(*_stream, SetListener(_)).WillByDefault([this](VSilKit::IRawByteStreamListener& listener) {
            _streamListener = &listener;
        });
        ON_CALL(*_stream, AsyncWriteSome(_)).WillByDefault([this](VSilKit::ConstBufferSequence sequence) {
            _writes.emplace_back(sequence.begin(), sequence.end());
        });
        ON_CALL(*_stream, Shutdown()).WillByDefault([this] { _isShutDown = true; });
        ON_CALL(*_stream, AsyncReadSome(_)).WillByDefault([this](VSilKit::MutableBufferSequence sequence) {
            _reads.emplace_back(sequence.begin(), sequence.end());
            ++_readCount;
        });

        _peer =
            std::make_unique<VAsioPeer>(&_listener, &_ioContext, std::move(stream), &_logger,
                                        std::make_unique<VSilKit::NoMetrics>(), &_pool, std::move(sharedMemoryOptions));
    }

    auto Peer() -> VAsioPeer&
    {
        return *_peer;
    }

    auto Listener() -> TestPeerListener&
    {
        return _listener;
    }

    //! Run what the peer has posted to its io context. Returns false if there was nothing.
    auto RunPosted() -> bool
    {
        auto posted = std::move(_posted);
        _posted.clear();
        for (const auto& function : posted)
        {
            function();
        }
        return !posted.empty();
    }

    auto IsShutDown() const -> bool
    {
        return _isShutDown;
    }

    auto WriteCount() const -> size_t
    {
        return _writes.size();
    }

    auto LastWrite() const -> const std::vector<VSilKit::ConstBuffer>&
    {
        return _writes.back();
    }

    auto ReadCount() const -> size_t
    {
        return _readCount;
    }

    //! The number of bytes that the pending read can take.
    auto OfferedReadSize() const -> size_t
    {
        size_t size{0};
        for (const auto& buffer : _reads.back())
        {
            size += buffer.GetSize();
        }
        return size;
    }

    //! Complete every pending write, the first ones with the given byte counts and the rest in full.
    //! Returns the bytes as they appeared on the wire.
    auto DrainWrites(std::deque<size_t> transferred = {}) -> std::vector<uint8_t>
    {
        std::vector<uint8_t> wire;
        while (_completedWrites < _writes.size())
        {
            const auto buffers = _writes[_completedWrites++];

            size_t total{0};
            for (const auto& buffer : buffers)
            {
                total += buffer.GetSize();
            }

            size_t count = total;
            if (!transferred.empty())
            {
                count = (std::min)(transferred.front(), total);
                transferred.pop_front();
            }

            auto remaining = count;
            for (const auto& buffer : buffers)
            {
                const auto n = (std::min)(remaining, buffer.GetSize());
                const auto* data = static_cast<const uint8_t*>(buffer.GetData());
                wire.insert(wire.end(), data, data + n);
                remaining -= n;
            }

            _streamListener->OnAsyncWriteSomeDone(*_stream, count);
        }
        return wire;
    }

    //! Deliver bytes to the peer, the first reads with the given byte counts and the rest as large
    //! as the offered read buffers allow.
    void Feed(const std::vector<uint8_t>& bytes, std::deque<size_t> chunks = {})
    {
        size_t offset{0};
        while (offset < bytes.size())
        {
            if (_isShutDown)
            {
                return;
            }
            ASSERT_FALSE(_reads.empty()) << "the peer did not request a read";
            const auto buffers = _reads.back();
            _reads.clear();

            size_t capacity{0};
            for (const auto& buffer : buffers)
            {
                capacity += buffer.GetSize();
            }

            auto count = (std::min)(capacity, bytes.size() - offset);
            if (!chunks.empty())
            {
                count = (std::min)(count, chunks.front());
                chunks.pop_front();
            }

            auto remaining = count;
            for (const auto& buffer : buffers)
            {
                const auto n = (std::min)(remaining, buffer.GetSize());
                std::memcpy(buffer.GetData(), bytes.data() + offset + (count - remaining), n);
                remaining -= n;
            }

            offset += count;
            _streamListener->OnAsyncReadSomeDone(*_stream, count);
        }
    }

private:
    ReceiveBlobPool _pool;
    NiceMock<VSilKit::MockIoContext> _ioContext;
    NiceMock<SilKit::Services::Logging::MockLogger> _logger;
    TestPeerListener _listener;

    NiceMock<VSilKit::MockRawByteStream>* _stream{nullptr};
    VSilKit::IRawByteStreamListener* _streamListener{nullptr};
    std::vector<std::vector<VSilKit::ConstBuffer>> _writes;
    size_t _completedWrites{0};
    size_t _readCount{0};
    std::vector<std::function<void()>> _posted;
    bool _isShutDown{false};
    std::vector<std::vector<VSilKit::MutableBuffer>> _reads;

    std::unique_ptr<VAsioPeer> _peer;
};

// ================================================================================
//  Sending
// ================================================================================

TEST(Test_VAsioPeer, small_message_is_written_as_one_inline_buffer)
{
    PeerUnderTest p;
    const auto event = MakeEvent(3, 1);

    p.Peer().SendSilKitMsg(SerializedMessage{event, From, EndpointId{42}});

    ASSERT_EQ(p.WriteCount(), 1u);
    EXPECT_EQ(p.LastWrite().size(), 1u);
    EXPECT_EQ(p.DrainWrites(), Reference(event, 42));
}

TEST(Test_VAsioPeer, medium_unshared_message_is_written_as_one_owned_buffer)
{
    PeerUnderTest p;
    const auto event = MakeEvent(512, 2);

    p.Peer().SendSilKitMsg(SerializedMessage{event, From, EndpointId{42}});

    ASSERT_EQ(p.WriteCount(), 1u);
    EXPECT_EQ(p.LastWrite().size(), 1u);
    EXPECT_EQ(p.DrainWrites(), Reference(event, 42));
}

TEST(Test_VAsioPeer, small_shared_message_is_inlined_with_the_peers_remote_index)
{
    PeerUnderTest p;
    const auto event = MakeEvent(3, 3);
    const SharedSerializedMessage shared{event, From};

    p.Peer().SendSilKitMsg(shared, EndpointId{77});

    ASSERT_EQ(p.WriteCount(), 1u);
    EXPECT_EQ(p.LastWrite().size(), 1u);
    EXPECT_EQ(p.DrainWrites(), Reference(event, 77));
}

TEST(Test_VAsioPeer, large_payload_is_written_without_copying_it)
{
    for (const bool isShared : {false, true})
    {
        PeerUnderTest p;
        const auto event = MakeEvent(OutOfLinePayloadThreshold, 2);

        if (isShared)
        {
            p.Peer().SendSilKitMsg(SharedSerializedMessage{event, From}, EndpointId{42});
        }
        else
        {
            p.Peer().SendSilKitMsg(SerializedMessage{event, From, EndpointId{42}});
        }

        ASSERT_EQ(p.WriteCount(), 1u);
        ASSERT_EQ(p.LastWrite().size(), 3u);
        EXPECT_EQ(p.LastWrite()[1].GetData(), event.data.AsSpan().data());
        EXPECT_EQ(p.DrainWrites(), Reference(event, 42));
    }
}

TEST(Test_VAsioPeer, fields_after_a_large_payload_are_written_behind_it)
{
    PeerUnderTest p;
    const SilKit::Services::Rpc::FunctionCallResponse response{
        std::chrono::nanoseconds{2}, SilKit::Util::Uuid{3, 4}, MakePayload(4096, 3),
        SilKit::Services::Rpc::FunctionCallResponse::Status::Success};

    p.Peer().SendSilKitMsg(SerializedMessage{response, From, EndpointId{42}});

    ASSERT_EQ(p.LastWrite().size(), 3u);
    EXPECT_EQ(p.LastWrite()[1].GetData(), response.data.AsSpan().data());
    EXPECT_EQ(p.DrainWrites({1, 100, 4000, 90}), Reference(response, 42));
}

TEST(Test_VAsioPeer, medium_shared_message_is_written_as_header_and_shared_body)
{
    PeerUnderTest p;
    const auto event = MakeEvent(512, 4);
    const SharedSerializedMessage shared{event, From};

    p.Peer().SendSilKitMsg(shared, EndpointId{77});

    ASSERT_EQ(p.WriteCount(), 1u);
    ASSERT_EQ(p.LastWrite().size(), 2u);
    EXPECT_EQ(p.LastWrite()[0].GetSize(), shared.Metadata().size());
    // the body is written from the shared bytes, not from a copy
    EXPECT_EQ(p.LastWrite()[1].GetData(), shared.Shared().AsSpan().data());
    EXPECT_EQ(p.DrainWrites(), Reference(event, 77));
}

TEST(Test_VAsioPeer, peers_share_the_body_but_write_their_own_remote_index)
{
    PeerUnderTest a;
    PeerUnderTest b;
    const auto event = MakeEvent(1024, 5);
    const SharedSerializedMessage shared{event, From};

    a.Peer().SendSilKitMsg(shared, EndpointId{5});
    b.Peer().SendSilKitMsg(shared, EndpointId{9});

    ASSERT_EQ(a.LastWrite().size(), 3u);
    ASSERT_EQ(b.LastWrite().size(), 3u);
    EXPECT_EQ(a.LastWrite()[1].GetData(), b.LastWrite()[1].GetData());
    EXPECT_EQ(a.DrainWrites(), Reference(event, 5));
    EXPECT_EQ(b.DrainWrites(), Reference(event, 9));
}

TEST(Test_VAsioPeer, partial_writes_resume_where_they_stopped)
{
    const auto event = MakeEvent(1024, 6);
    const SharedSerializedMessage shared{event, From};
    const auto expected = Reference(event, 77);
    const auto header = shared.SharedPos();
    const auto total = shared.TotalSize();

    const std::vector<std::deque<size_t>> splits{
        {0},
        {1},
        {header - 1},
        {header},
        {header + 1},
        {total - 1},
        {1, 1, 1, header, 0, 7, 100},
    };

    for (const auto& split : splits)
    {
        PeerUnderTest p;
        p.Peer().SendSilKitMsg(shared, EndpointId{77});
        EXPECT_EQ(p.DrainWrites(split), expected) << "first transfer: " << split.front();
    }
}

TEST(Test_VAsioPeer, partial_writes_of_an_owned_buffer_resume_where_they_stopped)
{
    PeerUnderTest p;
    const auto event = MakeEvent(1024, 7);

    p.Peer().SendSilKitMsg(SerializedMessage{event, From, EndpointId{42}});

    EXPECT_EQ(p.DrainWrites({1, 500, 0, 3}), Reference(event, 42));
}

TEST(Test_VAsioPeer, queued_items_keep_valid_headers)
{
    PeerUnderTest p;
    const auto first = MakeEvent(1024, 8);
    const auto second = MakeEvent(3, 9);
    const auto third = MakeEvent(2048, 10);
    const SharedSerializedMessage sharedFirst{first, From};
    const SharedSerializedMessage sharedSecond{second, From};
    const SharedSerializedMessage sharedThird{third, From};

    p.Peer().SendSilKitMsg(sharedFirst, EndpointId{1});
    p.Peer().SendSilKitMsg(sharedSecond, EndpointId{2});
    p.Peer().SendSilKitMsg(sharedThird, EndpointId{3});

    // only the first item is in flight, the others wait in the queue
    ASSERT_EQ(p.WriteCount(), 1u);
    EXPECT_EQ(p.DrainWrites({10}), Concat({Reference(first, 1), Reference(second, 2), Reference(third, 3)}));
}

TEST(Test_VAsioPeer, queued_items_are_gathered_into_one_write)
{
    PeerUnderTest p;
    const auto inFlight = MakeEvent(3, 16);
    const auto small = MakeEvent(3, 17);
    const auto owned = MakeEvent(1024, 18);
    const auto sharedEvent = MakeEvent(1024, 19);
    const SharedSerializedMessage shared{sharedEvent, From};

    p.Peer().SendSilKitMsg(SerializedMessage{inFlight, From, EndpointId{1}});
    p.Peer().SendSilKitMsg(SerializedMessage{small, From, EndpointId{2}});
    p.Peer().SendSilKitMsg(SerializedMessage{owned, From, EndpointId{3}});
    p.Peer().SendSilKitMsg(shared, EndpointId{4});

    EXPECT_EQ(p.DrainWrites(), Concat({Reference(inFlight, 1), Reference(small, 2), Reference(owned, 3),
                                       Reference(sharedEvent, 4)}));
    EXPECT_EQ(p.WriteCount(), 2u);
    // one for the small message, three around the payload of each of the others
    EXPECT_EQ(p.LastWrite().size(), 7u);
}

TEST(Test_VAsioPeer, partial_writes_of_gathered_items_resume_where_they_stopped)
{
    const auto inFlight = MakeEvent(3, 20);
    const auto small = MakeEvent(3, 21);
    const auto owned = MakeEvent(1024, 22);
    const auto sharedEvent = MakeEvent(1024, 23);
    const SharedSerializedMessage shared{sharedEvent, From};
    const auto expected = Concat(
        {Reference(inFlight, 1), Reference(small, 2), Reference(owned, 3), Reference(sharedEvent, 4)});
    const auto inFlightSize = Reference(inFlight, 1).size();
    const auto smallSize = Reference(small, 2).size();
    const auto ownedSize = Reference(owned, 3).size();

    const std::vector<std::deque<size_t>> splits{
        {smallSize - 1},
        {smallSize},
        {smallSize + 1},
        {smallSize + ownedSize},
        {smallSize + ownedSize + shared.SharedPos() + 1},
        {1, 1, smallSize, 0, ownedSize},
    };

    for (const auto& split : splits)
    {
        PeerUnderTest p;
        p.Peer().SendSilKitMsg(SerializedMessage{inFlight, From, EndpointId{1}});
        p.Peer().SendSilKitMsg(SerializedMessage{small, From, EndpointId{2}});
        p.Peer().SendSilKitMsg(SerializedMessage{owned, From, EndpointId{3}});
        p.Peer().SendSilKitMsg(shared, EndpointId{4});

        auto transferred = split;
        transferred.push_front(inFlightSize);
        EXPECT_EQ(p.DrainWrites(transferred), expected) << "first transfer: " << split.front();
    }
}

TEST(Test_VAsioPeer, gathering_is_limited_by_the_number_of_items)
{
    PeerUnderTest p;
    std::vector<uint8_t> expected;

    for (size_t i = 0; i < 1 + 2 * VAsioPeer::MaxItemsPerWrite; ++i)
    {
        const auto event = MakeEvent(3, static_cast<uint8_t>(i));
        p.Peer().SendSilKitMsg(SerializedMessage{event, From, EndpointId{i}});
        const auto reference = Reference(event, EndpointId{i});
        expected.insert(expected.end(), reference.begin(), reference.end());
    }

    EXPECT_EQ(p.DrainWrites(), expected);
    // the first item alone, then two full batches
    EXPECT_EQ(p.WriteCount(), 3u);
}

TEST(Test_VAsioPeer, gathering_stops_before_the_byte_limit_is_exceeded)
{
    PeerUnderTest p;
    const auto inFlight = MakeEvent(3, 24);
    const auto small = MakeEvent(3, 25);
    const auto large = MakeEvent(VAsioPeer::MaxBytesPerWrite, 26);
    const auto last = MakeEvent(3, 27);

    p.Peer().SendSilKitMsg(SerializedMessage{inFlight, From, EndpointId{1}});
    p.Peer().SendSilKitMsg(SerializedMessage{small, From, EndpointId{2}});
    p.Peer().SendSilKitMsg(SerializedMessage{large, From, EndpointId{3}});
    p.Peer().SendSilKitMsg(SerializedMessage{last, From, EndpointId{4}});

    EXPECT_EQ(p.DrainWrites(),
              Concat({Reference(inFlight, 1), Reference(small, 2), Reference(large, 3), Reference(last, 4)}));
    // the large item exceeds the limit on its own, so it is neither joined nor followed by another
    EXPECT_EQ(p.WriteCount(), 4u);
}

TEST(Test_VAsioPeer, body_outlives_the_shared_message)
{
    PeerUnderTest p;
    const auto event = MakeEvent(1024, 11);

    {
        const SharedSerializedMessage shared{event, From};
        p.Peer().SendSilKitMsg(shared, EndpointId{5});
    }

    EXPECT_EQ(p.DrainWrites(), Reference(event, 5));
}

TEST(Test_VAsioPeer, aggregation_concatenates_inline_owned_and_shared_items)
{
    PeerUnderTest p;
    p.Peer().EnableAggregation();

    const auto small = MakeEvent(3, 12);
    const auto owned = MakeEvent(1024, 13);
    const auto sharedEvent = MakeEvent(2048, 14);
    const SharedSerializedMessage shared{sharedEvent, From};
    const SilKit::Services::Orchestration::NextSimTask nextSimTask{std::chrono::nanoseconds{1},
                                                                   std::chrono::nanoseconds{2}};

    p.Peer().SendSilKitMsg(SerializedMessage{small, From, EndpointId{1}});
    p.Peer().SendSilKitMsg(SerializedMessage{owned, From, EndpointId{2}});
    p.Peer().SendSilKitMsg(shared, EndpointId{3});
    EXPECT_EQ(p.WriteCount(), 0u);

    p.Peer().SendSilKitMsg(SerializedMessage{nextSimTask, From, EndpointId{4}});

    ASSERT_EQ(p.WriteCount(), 1u);
    EXPECT_EQ(p.DrainWrites(), Concat({Reference(small, 1), Reference(owned, 2), Reference(sharedEvent, 3),
                                       Reference(nextSimTask, 4)}));
}

TEST(Test_VAsioPeer, aggregated_messages_are_written_before_a_later_unaggregated_one)
{
    PeerUnderTest p;
    p.Peer().EnableAggregation();

    const auto small = MakeEvent(3, 28);
    const auto owned = MakeEvent(1024, 29);
    const SilKit::Services::Orchestration::SystemCommand command{
        SilKit::Services::Orchestration::SystemCommand::Kind::AbortSimulation};

    p.Peer().SendSilKitMsg(SerializedMessage{small, From, EndpointId{1}});
    p.Peer().SendSilKitMsg(SerializedMessage{owned, From, EndpointId{2}});
    p.Peer().SendSilKitMsg(SerializedMessage{command, From, EndpointId{3}});

    EXPECT_EQ(p.DrainWrites(), Concat({Reference(small, 1), Reference(owned, 2), Reference(command, 3)}));
}

TEST(Test_VAsioPeer, shutdown_with_a_write_in_flight)
{
    PeerUnderTest p;
    const auto event = MakeEvent(1024, 15);
    const SharedSerializedMessage shared{event, From};

    p.Peer().SendSilKitMsg(shared, EndpointId{1});
    p.Peer().SendSilKitMsg(shared, EndpointId{2});
    p.Peer().Shutdown();

    // the in-flight write completes, the queued one was dropped
    EXPECT_EQ(p.DrainWrites(), Reference(event, 1));

    p.Peer().SendSilKitMsg(shared, EndpointId{3});
    EXPECT_EQ(p.WriteCount(), 1u);
}

// ================================================================================
//  Receiving, with and without the receive blob pool
// ================================================================================

class Test_VAsioPeerReceive : public testing::TestWithParam<bool>
{
protected:
    Test_VAsioPeerReceive()
        : p{GetParam()}
    {
        p.Listener().onData = [this](SerializedMessage& message) {
            storageSizes.push_back(message.GetStorageSize());
            auto event = message.Deserialize<WireDataMessageEvent>();
            payloads.push_back(ToStdVector(event.data.AsSpan()));
            if (retain)
            {
                retained.push_back(std::move(event));
            }
        };
        p.Peer().StartAsyncRead();
    }

    PeerUnderTest p;
    bool retain{false};
    std::vector<size_t> storageSizes;
    std::vector<std::vector<uint8_t>> payloads;
    std::vector<WireDataMessageEvent> retained;
};

TEST_P(Test_VAsioPeerReceive, payload_is_delivered_intact)
{
    const auto event = MakeEvent(1024, 1);

    p.Feed(Reference(event, 3));

    ASSERT_EQ(payloads.size(), 1u);
    EXPECT_EQ(payloads[0], ToStdVector(event.data.AsSpan()));
}

TEST_P(Test_VAsioPeerReceive, message_wrapping_the_ring_buffer_is_reassembled)
{
    // 41 bytes of headers, length prefix and timestamp around the payload
    const auto first = MakeEvent(4000 - 41, 2);
    const auto second = MakeEvent(500 - 41, 3);
    const auto firstBytes = Reference(first, 3);
    ASSERT_EQ(firstBytes.size(), 4000u);

    // NB: the first read leaves 10 bytes of the second message in the 4096 byte ring, so the
    //     rest of it is read into the wrapped free region
    p.Feed(Concat({firstBytes, Reference(second, 3)}), {4010});

    ASSERT_EQ(payloads.size(), 2u);
    EXPECT_EQ(payloads[0], ToStdVector(first.data.AsSpan()));
    EXPECT_EQ(payloads[1], ToStdVector(second.data.AsSpan()));
}

TEST_P(Test_VAsioPeerReceive, retained_payload_is_not_overwritten)
{
    const auto kept = MakeEvent(200, 4);

    retain = true;
    p.Feed(Reference(kept, 3));
    retain = false;

    // the retained payload pins its blob, so the following messages must not be read into it
    for (uint8_t seed = 5; seed < 10; ++seed)
    {
        p.Feed(Reference(MakeEvent(200, seed), 3));
    }

    ASSERT_EQ(retained.size(), 1u);
    EXPECT_EQ(ToStdVector(retained[0].data.AsSpan()), ToStdVector(kept.data.AsSpan()));
}

TEST_P(Test_VAsioPeerReceive, message_after_a_larger_one_is_viewed_exactly)
{
    // NB: small enough that the pooled blob of the first message is reused for the second
    const auto large = MakeEvent(2 * 1024, 5);
    const auto small = MakeEvent(100, 6);
    const auto smallBytes = Reference(small, 3);

    p.Feed(Reference(large, 3));
    p.Feed(smallBytes);

    ASSERT_EQ(payloads.size(), 2u);
    EXPECT_EQ(storageSizes[1], smallBytes.size());
    EXPECT_EQ(payloads[1], ToStdVector(small.data.AsSpan()));
}

TEST_P(Test_VAsioPeerReceive, message_above_the_pool_limit)
{
    const auto large = MakeEvent(ReceiveBlobPool::MaxBlobSize + 6 * 1024, 7);
    const auto small = MakeEvent(100, 8);

    p.Feed(Reference(large, 3));
    p.Feed(Reference(small, 3));

    ASSERT_EQ(payloads.size(), 2u);
    EXPECT_EQ(payloads[0], ToStdVector(large.data.AsSpan()));
    EXPECT_EQ(payloads[1], ToStdVector(small.data.AsSpan()));
}

TEST_P(Test_VAsioPeerReceive, messages_above_the_ring_buffer_capacity_between_small_ones)
{
    std::vector<uint8_t> bytes;
    std::vector<std::vector<uint8_t>> expected;
    uint8_t seed{0};
    for (const size_t size : {10, 5000, 20, 100000, 70000, 30, 4096, 4055, 4056, 40})
    {
        const auto event = MakeEvent(size, ++seed);
        const auto reference = Reference(event, 3);
        bytes.insert(bytes.end(), reference.begin(), reference.end());
        expected.push_back(ToStdVector(event.data.AsSpan()));
    }

    for (const size_t chunk : {size_t{1}, size_t{3}, size_t{4096}, size_t{4097}, size_t{5000}, bytes.size()})
    {
        payloads.clear();
        p.Feed(bytes, std::deque<size_t>(bytes.size() / chunk + 1, chunk));
        EXPECT_TRUE(payloads == expected) << "chunk size " << chunk;
    }
}

TEST_P(Test_VAsioPeerReceive, retained_large_payload_is_not_overwritten)
{
    const auto kept = MakeEvent(20000, 4);

    retain = true;
    p.Feed(Reference(kept, 3));
    retain = false;
    p.Feed(Reference(MakeEvent(20000, 5), 3));

    ASSERT_EQ(retained.size(), 1u);
    EXPECT_EQ(ToStdVector(retained[0].data.AsSpan()), ToStdVector(kept.data.AsSpan()));
}

TEST_P(Test_VAsioPeerReceive, any_sequence_of_messages_and_reads)
{
    std::mt19937 random{4711};
    const auto pick = [&random](std::initializer_list<size_t> values) {
        return *(values.begin() + random() % values.size());
    };

    for (int round = 0; round < 300; ++round)
    {
        SCOPED_TRACE(round);
        PeerUnderTest peer{GetParam()};
        peer.Peer().StartAsyncRead();
        const auto isRetaining = round % 3 == 0;
        std::vector<SilKit::Util::SharedSpan<uint8_t>> kept;
        std::vector<std::vector<uint8_t>> received;
        peer.Listener().onData = [&](SerializedMessage& message) {
            auto event = message.Deserialize<WireDataMessageEvent>();
            received.push_back(ToStdVector(event.data.AsSpan()));
            if (isRetaining)
            {
                kept.push_back(event.data);
            }
        };

        std::vector<std::vector<uint8_t>> expected;
        std::vector<uint8_t> bytes;
        for (int i = 0; i < 40; ++i)
        {
            const auto size = pick({0, 1, 100, 4000, 4030, 4096, 5000, 9000, 9000, 9000, 9000, 20'000});
            const auto event = MakeEvent(size, static_cast<uint8_t>(i));
            expected.push_back(ToStdVector(event.data.AsSpan()));
            const auto message = Reference(event, 42);
            bytes.insert(bytes.end(), message.begin(), message.end());
        }
        std::deque<size_t> chunks;
        for (int i = 0; i < 100; ++i)
        {
            chunks.push_back(pick({1, 2, 3, 5, 500, 4096, 9000, 9100, 50'000, 50'000, 50'000}));
        }
        peer.Feed(bytes, chunks);

        ASSERT_EQ(received, expected);
        for (size_t i = 0; i < kept.size(); ++i)
        {
            ASSERT_EQ(ToStdVector(kept[i].AsSpan()), expected[i]) << i;
        }
    }
}

TEST_P(Test_VAsioPeerReceive, repeated_large_messages_take_one_read_each)
{
    PeerUnderTest peer{GetParam()};
    peer.Peer().StartAsyncRead();
    size_t received{0};
    peer.Listener().onData = [&](SerializedMessage&) { ++received; };
    const auto message = Reference(MakeEvent(65536, 1), 42);

    peer.Feed(message);
    for (size_t i = 0; i < 5; ++i)
    {
        const auto readsBefore = peer.ReadCount();
        peer.Feed(message);
        EXPECT_EQ(peer.ReadCount(), readsBefore + 1);
    }
    EXPECT_EQ(received, 6u);
}

TEST_P(Test_VAsioPeerReceive, small_messages_after_a_large_one_stop_reading_ahead)
{
    PeerUnderTest peer{GetParam()};
    peer.Peer().StartAsyncRead();
    const auto small = Reference(MakeEvent(10, 1), 42);

    const auto initialSize = peer.OfferedReadSize();
    peer.Feed(Reference(MakeEvent(65536, 1), 42));
    EXPECT_GT(peer.OfferedReadSize(), 65536u);
    for (size_t i = 0; i < 100; ++i)
    {
        peer.Feed(small);
    }
    EXPECT_EQ(peer.OfferedReadSize(), initialSize);
}

TEST_P(Test_VAsioPeerReceive, byte_by_byte_delivery)
{
    const auto event = MakeEvent(300, 9);
    const auto bytes = Reference(event, 3);

    p.Feed(bytes, std::deque<size_t>(bytes.size(), 1));

    ASSERT_EQ(payloads.size(), 1u);
    EXPECT_EQ(payloads[0], ToStdVector(event.data.AsSpan()));
}

INSTANTIATE_TEST_SUITE_P(ReceiveBlobPool, Test_VAsioPeerReceive, testing::Values(true, false),
                         [](const testing::TestParamInfo<bool>& info) {
    return std::string{info.param ? "Enabled" : "Disabled"};
});

// ================================================================================
//  Shared memory
// ================================================================================

class Test_VAsioPeerSharedMemory : public testing::Test
{
protected:
    struct Side
    {
        explicit Side(std::chrono::microseconds spinDuration = {})
            : pool{std::make_shared<VSilKit::ShmPayloadPool>(4 * 1024 * 1024)}
            , peer{true, VAsioPeer::SharedMemoryOptions{pool, spinDuration}}
        {
            peer.Listener().onData = [this](SerializedMessage& message) {
                const auto event = message.Deserialize<WireDataMessageEvent>();
                received.emplace_back(event.timestamp.count(), ToStdVector(event.data.AsSpan()));
            };
            peer.Peer().StartAsyncRead();
        }

        void Send(size_t size)
        {
            WireDataMessageEvent event{std::chrono::nanoseconds{sentSizes.size()},
                                       MakePayload(size, static_cast<uint8_t>(sentSizes.size()))};
            sentSizes.push_back(size);
            peer.Peer().SendSilKitMsg(SerializedMessage{event, From, EndpointId{42}});
        }

        void SendControl(SharedMemoryControlKind kind, size_t truncatedBy = 0)
        {
            SharedMemoryControl control;
            control.kind = kind;
            control.segmentName = "silkit_00000000000000000000";
            auto bytes = SerializedMessage{control}.ReleaseStorage();
            bytes.resize(bytes.size() - truncatedBy);
            const auto size = static_cast<uint32_t>(bytes.size());
            std::memcpy(bytes.data(), &size, sizeof(size));
            peer.Feed(bytes);
        }

        std::shared_ptr<VSilKit::ShmPayloadPool> pool;
        std::vector<std::pair<int64_t, std::vector<uint8_t>>> received;
        std::vector<size_t> sentSizes;
        PeerUnderTest peer;
    };

    void SetUp() override
    {
        if (!VSilKit::SharedMemorySegment::IsSupported())
        {
            GTEST_SKIP() << "shared memory is not supported on this platform";
        }
    }

    static auto Transfer(Side& from, Side& to) -> bool
    {
        const auto bytes = from.peer.DrainWrites();
        socketBytes += bytes.size();
        if (to.peer.IsShutDown())
        {
            return false;
        }
        to.peer.Feed(bytes);
        return !bytes.empty();
    }

    static void RunUntilIdle(Side& a, Side& b)
    {
        for (size_t i = 0; i < 1'000'000; ++i)
        {
            const auto wasBusy = {a.peer.RunPosted(), b.peer.RunPosted(), Transfer(a, b), Transfer(b, a)};
            if (std::none_of(wasBusy.begin(), wasBusy.end(), [](bool isBusy) { return isBusy; }))
            {
                return;
            }
        }
        FAIL() << "the peers do not become idle";
    }

    static void ExpectEverythingReceived(const Side& from, const Side& to)
    {
        ASSERT_EQ(to.received.size(), from.sentSizes.size());
        for (size_t i = 0; i < to.received.size(); ++i)
        {
            ASSERT_EQ(to.received[i].first, static_cast<int64_t>(i));
            ASSERT_EQ(to.received[i].second, MakePayload(from.sentSizes[i], static_cast<uint8_t>(i))) << i;
        }
    }

    static size_t socketBytes;
};
size_t Test_VAsioPeerSharedMemory::socketBytes{0};

TEST_F(Test_VAsioPeerSharedMemory, large_payloads_do_not_pass_through_the_socket)
{
    Side a;
    Side b;
    a.peer.Peer().OfferSharedMemory();
    RunUntilIdle(a, b);
    // The first message creates the segment, and the second one offers it.
    for (int i = 0; i < 2; ++i)
    {
        a.Send(100'000);
        RunUntilIdle(a, b);
    }

    socketBytes = 0;
    for (int i = 0; i < 10; ++i)
    {
        a.Send(100'000);
        b.Send(10'000);
        RunUntilIdle(a, b);
    }

    EXPECT_LT(socketBytes, 5'000u);
    ExpectEverythingReceived(a, b);
    ExpectEverythingReceived(b, a);
}

TEST_F(Test_VAsioPeerSharedMemory, any_interleaving_keeps_the_order)
{
    std::mt19937 random{4711};
    for (int round = 0; round < 60; ++round)
    {
        SCOPED_TRACE(round);
        Side a{std::chrono::microseconds{round % 3 == 0 ? 20 : 0}};
        Side b;
        const size_t sizes[]{0, 10, 10, 10, 1500, 3000, 20'000, 100'000, 1'500'000};
        for (int step = 0; step < 400; ++step)
        {
            auto& side = random() % 2 == 0 ? a : b;
            auto& other = &side == &a ? b : a;
            switch (random() % 5)
            {
            case 0:
                side.Send(sizes[random() % (random() % 4 == 0 ? 9 : 6)]);
                break;
            case 1:
                side.peer.RunPosted();
                break;
            case 2:
            case 3:
                Transfer(side, other);
                break;
            case 4:
                if (step > round && random() % 10 == 0)
                {
                    a.peer.Peer().OfferSharedMemory();
                }
                break;
            }
        }
        RunUntilIdle(a, b);
        ExpectEverythingReceived(a, b);
        ExpectEverythingReceived(b, a);
        ASSERT_FALSE(a.peer.IsShutDown() || b.peer.IsShutDown());
    }
}

TEST_F(Test_VAsioPeerSharedMemory, unexpected_control_messages_disconnect_the_peer)
{
    using Kind = SharedMemoryControlKind;
    for (const auto kind : {Kind::Invalid, Kind::Accept, Kind::Reject, Kind::Switch, static_cast<Kind>(77)})
    {
        Side side;
        side.SendControl(kind);
        EXPECT_TRUE(side.peer.IsShutDown()) << static_cast<int>(kind);
    }

    for (const size_t truncatedBy : {1, 16, 20, 40})
    {
        Side side;
        side.SendControl(Kind::Offer, truncatedBy);
        EXPECT_TRUE(side.peer.IsShutDown()) << truncatedBy;
    }
}

TEST_F(Test_VAsioPeerSharedMemory, offer_that_cannot_be_opened_is_rejected)
{
    Side side;
    side.SendControl(SharedMemoryControlKind::Offer);

    EXPECT_FALSE(side.peer.IsShutDown());
    EXPECT_FALSE(side.peer.DrainWrites().empty());
    side.Send(10);
    EXPECT_EQ(side.peer.DrainWrites().empty(), false) << "must continue with the socket";
}

TEST_F(Test_VAsioPeerSharedMemory, any_sequence_of_control_messages_is_handled)
{
    std::mt19937 random{4711};
    for (int round = 0; round < 500; ++round)
    {
        SCOPED_TRACE(round);
        Side a;
        Side b;
        if (round % 2 == 0)
        {
            a.peer.Peer().OfferSharedMemory();
        }
        for (int i = 0; i < 10 && !a.peer.IsShutDown() && !b.peer.IsShutDown(); ++i)
        {
            if (random() % 2 == 0)
            {
                RunUntilIdle(a, b);
            }
            else
            {
                (random() % 2 == 0 ? a : b).SendControl(static_cast<SharedMemoryControlKind>(random() % 7));
                a.Send(random() % 3000);
            }
        }
    }
}

} // namespace
