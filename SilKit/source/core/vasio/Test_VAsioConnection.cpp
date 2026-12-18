// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

// fowards required for TestDataTypes because of  SilKitMsgTraits
#include "silkit/services/can/fwd_decl.hpp"
#include "silkit/services/ethernet/fwd_decl.hpp"
#include "silkit/services/flexray/fwd_decl.hpp"
#include "silkit/services/lin/fwd_decl.hpp"
#include "silkit/services/pubsub/fwd_decl.hpp"
#include "silkit/services/rpc/fwd_decl.hpp"
#include "silkit/services/orchestration/fwd_decl.hpp"
#include "silkit/services/logging/fwd_decl.hpp"

// internal types required for TestDataTypes because of SilKitMsgTraits
#include "wire/can/WireCanMessages.hpp"
#include "wire/pubsub/WireDataMessages.hpp"
#include "wire/ethernet/WireEthernetMessages.hpp"
#include "wire/flexray/WireFlexrayMessages.hpp"
#include "wire/lin/WireLinMessages.hpp"
#include "wire/rpc/WireRpcMessages.hpp"

#include "core/service/ServiceDatatypes.hpp"         //concrete, no forwards
#include "core/requests/RequestReplyDatatypes.hpp"    //concrete, no forwards
#include "core/internal/LoggingDatatypesInternal.hpp" //concrete, no forwards
#include "core/internal/OrchestrationDatatypes.hpp"   //concrete, no forwards

#include "core/internal/ProtocolVersion.hpp"
#include "core/internal/TestDataTypes.hpp" // must be included before VAsioConnection

#include "core/vasio/IVAsioPeer.hpp"
#include "core/internal/IMessageReceiver.hpp"

#include "core/vasio/VAsioConnection.hpp"
#include "core/vasio/VAsioConstants.hpp"
#include "core/mock/participant/MockParticipant.hpp" // for DummyLogger
#include "core/vasio/VAsioSerdes.hpp"
#include "core/vasio/SerializedMessage.hpp"
#include "services/orchestration/TimeProvider.hpp"

#include "services/logging/LoggerMessage.hpp"

#include <chrono>

#include "core/vasio/mock/MockVAsioPeer.hpp"

#include "gtest/gtest.h"
#include "gmock/gmock.h"

using namespace std::chrono_literals;
using namespace SilKit::Core;

using testing::Return;
using testing::ReturnRef;
using testing::_;

namespace {
struct MockSilKitMessageReceiver
    : public IMessageReceiver<Tests::Version1::TestMessage>
    , public IMessageReceiver<Tests::Version2::TestMessage>
    , public IMessageReceiver<Tests::TestFrameEvent>
    , public IServiceEndpoint
{
    ServiceDescriptor _serviceDescriptor;

    MockSilKitMessageReceiver()
    {
        _serviceDescriptor.SetServiceId(1);
        _serviceDescriptor.SetParticipantNameAndComputeId("MockSilkitMessageReceiver");

        ON_CALL(*this, GetServiceDescriptor()).WillByDefault(ReturnRef(_serviceDescriptor));
    }
    // IMessageReceiver<T>
    MOCK_METHOD(void, ReceiveMsg, (const SilKit::Core::IServiceEndpoint*, const Tests::Version1::TestMessage&),
                (override));
    MOCK_METHOD(void, ReceiveMsg, (const SilKit::Core::IServiceEndpoint*, const Tests::Version2::TestMessage&),
                (override));
    MOCK_METHOD(void, ReceiveMsg, (const SilKit::Core::IServiceEndpoint*, const Tests::TestFrameEvent&), (override));

    // IServiceEndpoint
    MOCK_METHOD(void, SetServiceDescriptor, (const ServiceDescriptor& serviceDescriptor), (override));
    MOCK_METHOD(const ServiceDescriptor&, GetServiceDescriptor, (), (override, const));
};


// adds some more behavior to MockVasioPeer
struct MockVAsioPeer2 : public MockVAsioPeer
{
    VAsioPeerInfo _peerInfo;
    ServiceDescriptor _serviceDescriptor;
    ProtocolVersion _protocolVersion;
    std::string _simulationName;

    MockVAsioPeer2()
    {
        _peerInfo.participantId = 1234;
        _peerInfo.participantName = "MockVAsioPeer";
        _peerInfo.acceptorUris.push_back("tcp://localhost:1234");

        _serviceDescriptor.SetServiceId(1);
        _serviceDescriptor.SetParticipantNameAndComputeId(_peerInfo.participantName);

        _protocolVersion = CurrentProtocolVersion();

        ON_CALL(*this, GetLocalAddress()).WillByDefault(Return("127.0.0.1"));
        ON_CALL(*this, GetRemoteAddress()).WillByDefault(Return("127.0.0.1"));
        ON_CALL(*this, GetSimulationName()).WillByDefault(ReturnRef(_simulationName));
        ON_CALL(*this, GetInfo()).WillByDefault(ReturnRef(_peerInfo));
        ON_CALL(*this, GetServiceDescriptor()).WillByDefault(ReturnRef(_serviceDescriptor));
        ON_CALL(*this, GetProtocolVersion()).WillByDefault(Return(_protocolVersion));
    }
};

//////////////////////////////////////////////////////////////////////
// Matchers
//////////////////////////////////////////////////////////////////////
MATCHER_P(AnnouncementReplyMatcher, validator,
          "Deserialize the MessageBuffer from the SerializedMessage and check the announcement's reply")
{
    SerializedMessage message = arg;
    auto reply = message.Deserialize<ParticipantAnnouncementReply>();
    return validator(reply);
}

MATCHER_P(ConfigOverrideReplyMatcher, validator,
          "Deserialize the MessageBuffer from the SerializedMessage and check the config override reply")
{
    SerializedMessage message = arg;
    auto reply = message.Deserialize<ConfigOverrideReply>();
    return validator(reply);
}

MATCHER_P(SubscriptionAcknowledgeMatcher, subscriber,
          "Deserialize the MessageBuffer from the SerializedMessage and check the subscriptions's ack")
{
    SerializedMessage message = arg;
    auto reply = message.Deserialize<SubscriptionAcknowledge>();
    return reply.status == SubscriptionAcknowledge::Status::Success && reply.subscriber == subscriber;
}

} // namespace

//////////////////////////////////////////////////////////////////////
// Test Fixture
//////////////////////////////////////////////////////////////////////

namespace SilKit {
namespace Core {

class Test_VAsioConnection : public testing::Test
{
protected:
    Test_VAsioConnection()
        : _connection(nullptr, &_dummyMetricsManager, {}, "Test_VAsioConnection", 1, &_timeProvider)
    {
        _connection.SetLoggerInternal(&_dummyLogger);
    }

    Tests::MockLogger _dummyLogger;
    Tests::DummyMetricsManager _dummyMetricsManager;
    Services::Orchestration::TimeProvider _timeProvider;
    VAsioConnection _connection;
    MockVAsioPeer2 _from;

    //we are a friend class
    // - allow selected access to private member
    template <typename MessageT, typename ServiceT>
    void RegisterSilKitMsgReceiver(SilKit::Core::IMessageReceiver<MessageT>* receiver)
    {
        _connection.RegisterSilKitMsgReceiver<MessageT, ServiceT>(receiver);
    }

    static auto ReceiveBlobPoolOf(const VAsioConnection& connection) -> const ReceiveBlobPool&
    {
        return connection._receiveBlobPool;
    }
};

} // namespace Core
} // namespace SilKit

//////////////////////////////////////////////////////////////////////
// Versioned initial handshake
//////////////////////////////////////////////////////////////////////

TEST_F(Test_VAsioConnection, unsupported_version_connect)
{
    ParticipantAnnouncement announcement{};
    announcement.peerInfo = _from.GetInfo();
    announcement.messageHeader.versionHigh = 1;

    SerializedMessage message(announcement);

    auto validator = [](const ParticipantAnnouncementReply& reply) {
        return reply.status == ParticipantAnnouncementReply::Status::Failed;
    };
    EXPECT_CALL(_from, SendSilKitMsg(AnnouncementReplyMatcher(validator))).Times(1);
    _connection.OnSocketData(&_from, message);
}

TEST_F(Test_VAsioConnection, unsupported_version_reply_from_registry_should_throw)
{
    ParticipantAnnouncementReply reply{};
    reply.remoteHeader.versionHigh = 1;
    reply.remoteHeader.versionLow = 1;
    reply.status = ParticipantAnnouncementReply::Status::Failed;

    // a failed connection to a registry is fatal
    _from._peerInfo.participantId = REGISTRY_PARTICIPANT_ID;

    SerializedMessage message(reply);
    EXPECT_THROW(_connection.OnSocketData(&_from, message), SilKit::ProtocolError);
}

TEST_F(Test_VAsioConnection, supported_version_reply_from_registry_must_not_throw)
{
    ParticipantAnnouncementReply reply{};
    reply.status = ParticipantAnnouncementReply::Status::Success;

    _from._peerInfo.participantId = REGISTRY_PARTICIPANT_ID;

    SerializedMessage message(reply);
    EXPECT_NO_THROW(_connection.OnSocketData(&_from, message));
}

TEST_F(Test_VAsioConnection, current_version_connect)
{
    ParticipantAnnouncement announcement{}; //sets correct version in header
    announcement.peerInfo = _from.GetInfo();

    SerializedMessage message(announcement);

    auto validator = [](const ParticipantAnnouncementReply& reply) {
        return reply.status == ParticipantAnnouncementReply::Status::Success;
    };
    EXPECT_CALL(_from, SendSilKitMsg(AnnouncementReplyMatcher(validator))).Times(1);

    _connection.OnSocketData(&_from, message);
}

TEST_F(Test_VAsioConnection, config_override_messages_are_ignored)
{
    // Only a registry has a receiver for the request, and replies never belong to a VAsioConnection. The request
    // arrives from a peer that has not announced itself.
    _from._protocolVersion = ProtocolVersion{};
    ON_CALL(_from, GetProtocolVersion()).WillByDefault(Return(_from._protocolVersion));

    EXPECT_CALL(_from, SendSilKitMsg(testing::Matcher<SerializedMessage>(_))).Times(0);

    ConfigOverrideRequest request{};
    request.simulationName = "sim";
    request.participantName = "ECU_FL";
    SerializedMessage requestMessage{request};
    EXPECT_NO_THROW(_connection.OnSocketData(&_from, requestMessage));

    ConfigOverrideReply reply{};
    reply.status = ConfigOverrideReply::Status::Success;
    SerializedMessage replyMessage{reply};
    EXPECT_NO_THROW(_connection.OnSocketData(&_from, replyMessage));
}

TEST_F(Test_VAsioConnection, config_override_request_with_unsupported_version_fails_the_reply)
{
    // Like the announcement: a protocol mismatch is answered with a failed reply, and the receiver is not called.
    _from._protocolVersion = ProtocolVersion{};
    ON_CALL(_from, GetProtocolVersion()).WillByDefault(Return(_from._protocolVersion));

    testing::MockFunction<void(IVAsioPeer*, ConfigOverrideRequest)> receiver;
    EXPECT_CALL(receiver, Call(_, _)).Times(0);
    _connection.RegisterMessageReceiver(receiver.AsStdFunction());

    ConfigOverrideRequest request{};
    request.messageHeader.versionHigh = 1;
    request.simulationName = "sim";
    request.participantName = "ECU_FL";
    SerializedMessage message{request};

    auto validator = [](const ConfigOverrideReply& reply) {
        return reply.status == ConfigOverrideReply::Status::Failed && !reply.diagnostic.empty();
    };
    EXPECT_CALL(_from, SendSilKitMsg(ConfigOverrideReplyMatcher(validator))).Times(1);

    _connection.OnSocketData(&_from, message);
}

TEST_F(Test_VAsioConnection, config_override_request_with_current_version_is_passed_to_the_receiver)
{
    _from._protocolVersion = ProtocolVersion{};
    ON_CALL(_from, GetProtocolVersion()).WillByDefault(Return(_from._protocolVersion));

    testing::MockFunction<void(IVAsioPeer*, ConfigOverrideRequest)> receiver;
    EXPECT_CALL(receiver, Call(&_from, testing::Field(&ConfigOverrideRequest::participantName, "ECU_FL"))).Times(1);
    _connection.RegisterMessageReceiver(receiver.AsStdFunction());

    // Answering is the receiver's job, so the connection itself sends nothing.
    EXPECT_CALL(_from, SendSilKitMsg(testing::Matcher<SerializedMessage>(_))).Times(0);

    ConfigOverrideRequest request{}; // sets the current version in the header
    request.simulationName = "sim";
    request.participantName = "ECU_FL";
    SerializedMessage message{request};

    _connection.OnSocketData(&_from, message);
}

//////////////////////////////////////////////////////////////////////
// Versioned subscriptions: test backward compatibility
//////////////////////////////////////////////////////////////////////

// Disabled because we do not have a versioned Ser/Des that detects
// the different version used for transmission, this is a work in progress.
TEST_F(Test_VAsioConnection, DISABLED_versioned_send_testmessage)
{
    // We send a 'version1', but expect to receive a 'version2'
    Tests::Version1::TestMessage message;
    message.integer = 1234;
    message.str = "1234";

    // Setup subscriptions for transmisison
    using MessageTrait = SilKit::Core::SilKitMsgTraits<decltype(message)>;
    VAsioMsgSubscriber subscriber;
    subscriber.msgTypeName = MessageTrait::SerdesName();
    subscriber.networkName = "unittest";
    subscriber.version = MessageTrait::Version();
    subscriber.receiverIdx = 0; //the first receiver

    EXPECT_TRUE(subscriber.version == 1);

    // ReceiveSubscriptionAnnouncement -> sets internal structures up
    auto subscriberBuffer = SerializedMessage(subscriber);
    EXPECT_CALL(_from, SendSilKitMsg(SubscriptionAcknowledgeMatcher(subscriber))).Times(1);
    _connection.OnSocketData(&_from, subscriberBuffer);

    // Create a receiver with index 0 and a different TestMessage _version_
    MockSilKitMessageReceiver mockReceiver;
    RegisterSilKitMsgReceiver<Tests::Version2::TestMessage, MockSilKitMessageReceiver>(&mockReceiver);

    // the actual message
    auto buffer = SerializedMessage(message, _from.GetServiceDescriptor().to_endpointAddress(), subscriber.receiverIdx);

    _connection.OnSocketData(&_from, buffer);
}

//////////////////////////////////////////////////////////////////////
// Receive buffer pool configuration
//////////////////////////////////////////////////////////////////////

TEST_F(Test_VAsioConnection, receive_buffer_pool_is_enabled_by_default)
{
    EXPECT_TRUE(ReceiveBlobPoolOf(_connection).IsEnabled());
}

TEST_F(Test_VAsioConnection, receive_buffer_pool_follows_the_configuration)
{
    SilKit::Config::ParticipantConfiguration config;
    config.experimental.useReceiveBufferPool = false;

    VAsioConnection connection{nullptr, &_dummyMetricsManager, config, "Test_VAsioConnection", 1, &_timeProvider};

    EXPECT_FALSE(ReceiveBlobPoolOf(connection).IsEnabled());
}
