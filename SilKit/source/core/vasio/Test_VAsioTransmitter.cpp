// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "core/vasio/VAsioTransmitter.hpp"

#include <memory>
#include <vector>

#include "core/vasio/mock/MockVAsioPeer.hpp"
#include "services/logging/MockLogger.hpp"
#include "wire/pubsub/WireDataMessages.hpp"

#include "gtest/gtest.h"
#include "gmock/gmock.h"

namespace {

using namespace SilKit::Core;
using namespace SilKit::Services::PubSub;
using testing::NiceMock;

struct MockServiceEndpoint : IServiceEndpoint
{
    ServiceDescriptor descriptor;

    MockServiceEndpoint()
    {
        descriptor.SetParticipantNameAndComputeId("SenderParticipant");
        descriptor.SetServiceId(2);
    }

    void SetServiceDescriptor(const ServiceDescriptor& value) override
    {
        descriptor = value;
    }

    auto GetServiceDescriptor() const -> const ServiceDescriptor& override
    {
        return descriptor;
    }
};

//! What one peer observed, captured while the shared message is still alive.
struct Observation
{
    const void* messageIdentity{nullptr};
    const void* sharedData{nullptr};
    size_t sharedSize{0};
    EndpointId remoteIdx{0};
};

auto Observe(const SharedSerializedMessage& msg, EndpointId remoteIdx) -> Observation
{
    Observation observation;
    observation.messageIdentity = &msg;
    observation.sharedData = msg.Shared().AsSpan().data();
    observation.sharedSize = msg.Shared().size();
    observation.remoteIdx = remoteIdx;
    return observation;
}

TEST(Test_VAsioTransmitter, serializes_once_and_shares_the_bytes_across_peers)
{
    NiceMock<SilKit::Services::Logging::MockLogger> logger;
    VAsioTransmitter<WireDataMessageEvent> transmitter{&logger};

    constexpr size_t numPeers = 4;

    std::vector<VAsioPeerInfo> peerInfos(numPeers);
    for (size_t i = 0; i < numPeers; ++i)
    {
        peerInfos[i].participantName = "Peer" + std::to_string(i);
        peerInfos[i].participantId = i + 1;
    }

    std::vector<Observation> observations;
    std::vector<std::unique_ptr<NiceMock<MockVAsioPeer>>> peers;

    for (size_t i = 0; i < numPeers; ++i)
    {
        auto peer = std::make_unique<NiceMock<MockVAsioPeer>>();
        ON_CALL(*peer, GetInfo()).WillByDefault(testing::ReturnRef(peerInfos[i]));

        EXPECT_CALL(*peer, SendSilKitMsg(testing::Matcher<const SharedSerializedMessage&>(testing::_), testing::_))
            .Times(1)
            .WillOnce([&observations](const SharedSerializedMessage& msg, EndpointId remoteIdx) {
            observations.push_back(Observe(msg, remoteIdx));
        });

        // fan-out must no longer go through the per-peer serializing overload
        EXPECT_CALL(*peer, SendSilKitMsg(testing::Matcher<SerializedMessage>(testing::_))).Times(0);

        peers.emplace_back(std::move(peer));
    }

    for (size_t i = 0; i < numPeers; ++i)
    {
        transmitter.AddRemoteReceiver(peers[i].get(), static_cast<EndpointId>(100 + i));
    }
    ASSERT_EQ(transmitter.GetNumberOfRemoteReceivers(), numPeers);

    MockServiceEndpoint from;
    const std::vector<uint8_t> payload(512, 0x5A);
    WireDataMessageEvent event{std::chrono::nanoseconds{1234}, payload};

    transmitter.ReceiveMsg(&from, event);

    ASSERT_EQ(observations.size(), numPeers);

    for (size_t i = 1; i < numPeers; ++i)
    {
        // one serialized message object was handed to every peer
        EXPECT_EQ(observations[i].messageIdentity, observations[0].messageIdentity);
        // and every peer views the very same bytes, so the payload was not copied per peer
        EXPECT_EQ(observations[i].sharedData, observations[0].sharedData);
        EXPECT_EQ(observations[i].sharedSize, observations[0].sharedSize);
    }

    // the payload is actually in the shared bytes
    EXPECT_GE(observations[0].sharedSize, payload.size());

    for (size_t i = 0; i < numPeers; ++i)
    {
        EXPECT_EQ(observations[i].remoteIdx, static_cast<EndpointId>(100 + i));
    }
}

TEST(Test_VAsioTransmitter, a_single_receiver_is_sent_one_contiguous_message)
{
    // With nothing to share, the shared form would only cost an allocation and split the write,
    // so the transmitter must fall back to serializing directly for that one peer.
    NiceMock<SilKit::Services::Logging::MockLogger> logger;
    VAsioTransmitter<WireDataMessageEvent> transmitter{&logger};

    VAsioPeerInfo peerInfo;
    peerInfo.participantName = "TheOnlyPeer";
    peerInfo.participantId = 1;

    auto peer = std::make_unique<NiceMock<MockVAsioPeer>>();
    ON_CALL(*peer, GetInfo()).WillByDefault(testing::ReturnRef(peerInfo));

    EndpointId observedRemoteIndex{0};

    EXPECT_CALL(*peer, SendSilKitMsg(testing::Matcher<SerializedMessage>(testing::_)))
        .Times(1)
        .WillOnce([&observedRemoteIndex](SerializedMessage msg) { observedRemoteIndex = msg.GetRemoteIndex(); });

    // the shared overload must not be used at all for a single receiver
    EXPECT_CALL(*peer, SendSilKitMsg(testing::Matcher<const SharedSerializedMessage&>(testing::_),
                                     testing::_))
        .Times(0);

    transmitter.AddRemoteReceiver(peer.get(), EndpointId{42});
    ASSERT_EQ(transmitter.GetNumberOfRemoteReceivers(), 1u);

    MockServiceEndpoint from;
    const std::vector<uint8_t> payload(16, 0x7E);
    WireDataMessageEvent event{std::chrono::nanoseconds{99}, payload};

    transmitter.ReceiveMsg(&from, event);

    EXPECT_EQ(observedRemoteIndex, EndpointId{42});
}

TEST(Test_VAsioTransmitter, metadata_and_shared_bytes_partition_the_message)
{
    const EndpointAddress from{1, 2};

    for (const size_t payloadSize : {size_t{3}, size_t{256}, OutOfLinePayloadThreshold, 4 * OutOfLinePayloadThreshold})
    {
        const std::vector<uint8_t> payload(payloadSize, 0x33);
        const WireDataMessageEvent event{std::chrono::nanoseconds{7}, payload};

        const SharedSerializedMessage msg{event, from};

        const auto metadata = msg.Metadata();
        const auto shared = msg.Shared().AsSpan();
        ASSERT_LE(msg.SharedPos(), metadata.size());

        std::vector<uint8_t> bytes{metadata.begin(), metadata.begin() + msg.SharedPos()};
        bytes.insert(bytes.end(), shared.begin(), shared.end());
        bytes.insert(bytes.end(), metadata.begin() + msg.SharedPos(), metadata.end());

        EXPECT_EQ(bytes, SerializedMessage(event, from, EndpointId{0}).ReleaseStorage()) << payloadSize;
        EXPECT_EQ(bytes.size(), msg.TotalSize());
        EXPECT_LE(msg.RemoteIndexOffset() + sizeof(EndpointId), shared.empty() ? metadata.size() : msg.SharedPos());
    }
}

TEST(Test_VAsioTransmitter, a_large_payload_is_shared_without_copying_it)
{
    const WireDataMessageEvent event{std::chrono::nanoseconds{7},
                                     std::vector<uint8_t>(OutOfLinePayloadThreshold, 0x33)};

    const SharedSerializedMessage msg{event, EndpointAddress{1, 2}};

    EXPECT_EQ(msg.Shared().AsSpan().data(), event.data.AsSpan().data());
}

TEST(Test_VAsioTransmitter, does_not_serialize_without_remote_receivers)
{
    NiceMock<SilKit::Services::Logging::MockLogger> logger;
    VAsioTransmitter<WireDataMessageEvent> transmitter{&logger};

    MockServiceEndpoint from;
    WireDataMessageEvent event{std::chrono::nanoseconds{1}, std::vector<uint8_t>{1, 2, 3}};

    EXPECT_EQ(transmitter.GetNumberOfRemoteReceivers(), 0u);
    EXPECT_NO_THROW(transmitter.ReceiveMsg(&from, event));
}

} // namespace
