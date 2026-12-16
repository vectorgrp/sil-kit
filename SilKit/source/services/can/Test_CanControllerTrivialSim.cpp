// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include <chrono>
#include <functional>
#include <string>

#include "gtest/gtest.h"
#include "gmock/gmock.h"

#include "silkit/services/can/string_utils.hpp"
#include "silkit/util/HandlerId.hpp"

#include "core/mock/participant/MockParticipant.hpp"
#include "tracing/mock/MockTraceSink.hpp"

#include "services/can/CanController.hpp"
#include "services/can/CanDatatypesUtils.hpp"

namespace {

using namespace std::chrono_literals;

using testing::Return;
using testing::A;
using testing::An;
using testing::_;
using testing::InSequence;
using testing::NiceMock;

using namespace SilKit::Core;
using namespace SilKit::Services::Can;
using SilKit::Util::HandlerId;

using SilKit::Core::Tests::DummyParticipant;

MATCHER_P(CanTransmitAckWithouthTransmitIdMatcher, truthAck, "")
{
    *result_listener << "matches CanTransmitAcks without checking the transmit id";
    auto frame1 = truthAck;
    auto frame2 = arg;
    return frame1.canId == frame2.canId && frame1.status == frame2.status && frame1.timestamp == frame2.timestamp;
}

auto ACanFrameEventWith(SilKit::Services::TransmitDirection direction) -> testing::Matcher<CanFrameEvent>
{
    return testing::Field(&CanFrameEvent::direction, direction);
}

auto AWireCanFrameEventWith(SilKit::Services::TransmitDirection direction) -> testing::Matcher<const WireCanFrameEvent&>
{
    return testing::Field(&WireCanFrameEvent::direction, direction);
}

class MockParticipant : public DummyParticipant
{
public:
    MOCK_METHOD2(SendMsg, void(const IServiceEndpoint*, const WireCanFrameEvent&));
    MOCK_METHOD2(SendMsg, void(const IServiceEndpoint*, const CanFrameTransmitEvent&));
    MOCK_METHOD2(SendMsg, void(const IServiceEndpoint*, const CanConfigureBaudrate&));
    MOCK_METHOD2(SendMsg, void(const IServiceEndpoint*, const CanSetControllerMode&));
    MOCK_METHOD2(SendMsg, void(const IServiceEndpoint*, const WireCanErrorFrameEvent&));
};

class CanControllerCallbacks
{
public:
    MOCK_METHOD2(FrameHandler, void(ICanController*, CanFrameEvent));
    MOCK_METHOD2(StateChangeHandler, void(ICanController*, CanStateChangeEvent));
    MOCK_METHOD2(ErrorStateChangeHandler, void(ICanController*, CanErrorStateChangeEvent));
    MOCK_METHOD2(FrameTransmitHandler, void(ICanController*, CanFrameTransmitEvent));
    MOCK_METHOD2(FrameWithChecksumsHandler,
                 void(ICanController*, SilKit::Experimental::Services::Can::CanFrameEventWithChecksums));
    MOCK_METHOD2(ErrorFrameHandler, void(ICanController*, SilKit::Experimental::Services::Can::CanErrorFrameEvent));
    MOCK_METHOD2(ErrorFrameTransmitHandler,
                 void(ICanController*, SilKit::Experimental::Services::Can::CanErrorFrameTransmitEvent));
};

class Test_CanControllerTrivialSim : public testing::Test
{
public:
    Test_CanControllerTrivialSim(){};
};

TEST(Test_CanControllerTrivialSim, send_can_frame)
{
    MockParticipant mockParticipant;

    ServiceDescriptor senderDescriptor{};
    senderDescriptor.SetParticipantNameAndComputeId("canControllerPlaceholder");
    senderDescriptor.SetServiceId(17);
    SilKit::Config::CanController cfg;

    CanController canController(&mockParticipant, cfg, mockParticipant.GetTimeProvider());
    canController.SetServiceDescriptor(senderDescriptor);
    canController.Start();

    WireCanFrameEvent testFrameEvent{};
    testFrameEvent.timestamp = 0ns;
    testFrameEvent.userContext = 0;

    EXPECT_CALL(mockParticipant, SendMsg(&canController, testFrameEvent)).Times(1);
    EXPECT_CALL(mockParticipant.mockTimeProvider, Now()).Times(1);

    canController.SendFrame(ToCanFrame(testFrameEvent.frame));
}

TEST(Test_CanControllerTrivialSim, receive_can_message)
{
    using namespace std::placeholders;

    ServiceDescriptor senderDescriptor{};
    senderDescriptor.SetParticipantNameAndComputeId("canControllerPlaceholder");
    senderDescriptor.SetServiceId(17);

    MockParticipant mockParticipant;
    CanControllerCallbacks callbackProvider;
    SilKit::Config::CanController cfg;

    CanController canController(&mockParticipant, cfg, mockParticipant.GetTimeProvider());
    canController.AddFrameHandler(std::bind(&CanControllerCallbacks::FrameHandler, &callbackProvider, _1, _2));
    canController.Start();

    WireCanFrameEvent testFrameEvent{};
    testFrameEvent.frame.canId = 16;
    testFrameEvent.direction = SilKit::Services::TransmitDirection::RX;
    testFrameEvent.userContext = (void*)1234;

    auto canFrameEvent = ToCanFrameEvent(testFrameEvent);
    canFrameEvent.userContext = 0;

    EXPECT_CALL(callbackProvider, FrameHandler(&canController, canFrameEvent)).Times(1);

    CanController canControllerPlaceholder(&mockParticipant, cfg, mockParticipant.GetTimeProvider());
    canControllerPlaceholder.SetServiceDescriptor(senderDescriptor);
    canController.ReceiveMsg(&canControllerPlaceholder, testFrameEvent);
}

TEST(Test_CanControllerTrivialSim, receive_can_message_rx_filter1)
{
    using namespace std::placeholders;

    ServiceDescriptor senderDescriptor{};
    senderDescriptor.SetParticipantNameAndComputeId("canControllerPlaceholder");
    senderDescriptor.SetServiceId(17);

    MockParticipant mockParticipant;
    CanControllerCallbacks callbackProvider;
    SilKit::Config::CanController cfg;
    CanController canController(&mockParticipant, cfg, mockParticipant.GetTimeProvider());
    canController.AddFrameHandler(std::bind(&CanControllerCallbacks::FrameHandler, &callbackProvider, _1, _2),
                                  (SilKit::Services::DirectionMask)SilKit::Services::TransmitDirection::RX);
    canController.Start();

    WireCanFrameEvent testFrameEvent{};
    testFrameEvent.frame.canId = 16;
    testFrameEvent.direction = SilKit::Services::TransmitDirection::RX;
    testFrameEvent.userContext = (void*)1234;

    auto canFrameEvent = ToCanFrameEvent(testFrameEvent);
    canFrameEvent.userContext = 0;

    EXPECT_CALL(callbackProvider, FrameHandler(&canController, canFrameEvent)).Times(1);

    CanController canControllerPlaceholder(&mockParticipant, cfg, mockParticipant.GetTimeProvider());
    canControllerPlaceholder.SetServiceDescriptor(senderDescriptor);
    canController.ReceiveMsg(&canControllerPlaceholder, testFrameEvent);
}


TEST(Test_CanControllerTrivialSim, receive_can_message_rx_filter2)
{
    using namespace std::placeholders;

    ServiceDescriptor senderDescriptor{};
    senderDescriptor.SetParticipantNameAndComputeId("canControllerPlaceholder");
    senderDescriptor.SetServiceId(17);

    MockParticipant mockParticipant;
    CanControllerCallbacks callbackProvider;

    SilKit::Config::CanController cfg;
    CanController canController(&mockParticipant, cfg, mockParticipant.GetTimeProvider());
    canController.AddFrameHandler(std::bind(&CanControllerCallbacks::FrameHandler, &callbackProvider, _1, _2),
                                  (SilKit::Services::DirectionMask)SilKit::Services::TransmitDirection::TX);
    canController.Start();

    WireCanFrameEvent testFrameEvent{};
    testFrameEvent.frame.canId = 16;
    testFrameEvent.direction = SilKit::Services::TransmitDirection::RX;

    EXPECT_CALL(callbackProvider, FrameHandler(&canController, ToCanFrameEvent(testFrameEvent))).Times(0);

    CanController canControllerPlaceholder(&mockParticipant, cfg, mockParticipant.GetTimeProvider());
    canControllerPlaceholder.SetServiceDescriptor(senderDescriptor);
    canController.ReceiveMsg(&canControllerPlaceholder, testFrameEvent);
}

TEST(Test_CanControllerTrivialSim, receive_can_message_tx_filter1)
{
    using namespace std::placeholders;

    ServiceDescriptor senderAddress{"P1", "N1", "C1", 4};

    MockParticipant mockParticipant;
    CanControllerCallbacks callbackProvider;

    SilKit::Config::CanController cfg;
    CanController canController(&mockParticipant, cfg, mockParticipant.GetTimeProvider());
    canController.AddFrameHandler(std::bind(&CanControllerCallbacks::FrameHandler, &callbackProvider, _1, _2),
                                  (SilKit::Services::DirectionMask)SilKit::Services::TransmitDirection::TX);
    canController.Start();

    WireCanFrameEvent testFrameEvent{};
    testFrameEvent.frame.canId = 16;
    testFrameEvent.direction = SilKit::Services::TransmitDirection::TX;

    EXPECT_CALL(callbackProvider, FrameHandler(&canController, ToCanFrameEvent(testFrameEvent))).Times(1);
    EXPECT_CALL(mockParticipant.mockTimeProvider, Now()).Times(1);

    CanController canControllerPlaceholder(&mockParticipant, cfg, mockParticipant.GetTimeProvider());
    canControllerPlaceholder.SetServiceDescriptor(senderAddress);
    canController.SendFrame(ToCanFrame(testFrameEvent.frame));
}


TEST(Test_CanControllerTrivialSim, frame_with_checksums_handler_gets_zero_checksums)
{
    using namespace std::placeholders;

    MockParticipant mockParticipant;
    CanControllerCallbacks callbackProvider;

    SilKit::Config::CanController cfg;
    CanController canController(&mockParticipant, cfg, mockParticipant.GetTimeProvider());
    canController.AddFrameWithChecksumsHandler(
        std::bind(&CanControllerCallbacks::FrameWithChecksumsHandler, &callbackProvider, _1, _2),
        (SilKit::Services::DirectionMask)SilKit::Services::TransmitDirection::TX);
    canController.Start();

    WireCanFrameEvent testFrameEvent{};
    testFrameEvent.frame.canId = 16;
    testFrameEvent.direction = SilKit::Services::TransmitDirection::TX;

    // Without a network simulator, the checksum fields are 0
    const SilKit::Experimental::Services::Can::CanFrameEventWithChecksums expected{ToCanFrameEvent(testFrameEvent), {}};
    EXPECT_CALL(callbackProvider, FrameWithChecksumsHandler(&canController, expected)).Times(1);
    EXPECT_CALL(mockParticipant.mockTimeProvider, Now()).Times(1);

    canController.SendFrame(ToCanFrame(testFrameEvent.frame));
}

TEST(Test_CanControllerTrivialSim, send_error_frame_is_delivered_to_others_and_to_self_without_network_simulator)
{
    using namespace std::placeholders;
    using SilKit::Experimental::Services::Can::CanErrorFrameRequest;
    using SilKit::Experimental::Services::Can::CanErrorSide;
    using SilKit::Experimental::Services::Can::CanErrorType;

    MockParticipant mockParticipant;
    CanControllerCallbacks callbackProvider;
    SilKit::Config::CanController cfg;

    CanController canController(&mockParticipant, cfg, mockParticipant.GetTimeProvider());
    canController.AddErrorFrameHandler(
        std::bind(&CanControllerCallbacks::ErrorFrameHandler, &callbackProvider, _1, _2));
    canController.AddErrorFrameTransmitHandler(
        std::bind(&CanControllerCallbacks::ErrorFrameTransmitHandler, &callbackProvider, _1, _2));
    canController.Start();

    CanErrorFrameRequest request{};
    request.errorType = CanErrorType::CrcError;
    request.errorSide = CanErrorSide::Rx;
    request.errorBitPosition = 33;
    request.errorBitsDominant = 6;
    request.errorBitsRecessive = 8;
    void* const userContext = reinterpret_cast<void*>(0x2076);

    // The others get the error frame as RX, as requested
    EXPECT_CALL(mockParticipant,
                SendMsg(&canController,
                        testing::Matcher<const WireCanErrorFrameEvent&>(testing::AllOf(
                            testing::Field(&WireCanErrorFrameEvent::direction, SilKit::Services::TransmitDirection::RX),
                            testing::Field(&WireCanErrorFrameEvent::errorType, CanErrorType::CrcError),
                            testing::Field(&WireCanErrorFrameEvent::errorSide, CanErrorSide::Rx),
                            testing::Field(&WireCanErrorFrameEvent::errorBitPosition, 33),
                            testing::Field(&WireCanErrorFrameEvent::errorBitsDominant, 6),
                            testing::Field(&WireCanErrorFrameEvent::errorBitsRecessive, 8)))))
        .Times(1);
    // The sender gets it as TX, and the result of the request
    EXPECT_CALL(callbackProvider,
                ErrorFrameHandler(&canController,
                                  testing::Field(&SilKit::Experimental::Services::Can::CanErrorFrameEvent::direction,
                                                 SilKit::Services::TransmitDirection::TX)))
        .Times(1);
    EXPECT_CALL(
        callbackProvider,
        ErrorFrameTransmitHandler(
            &canController,
            testing::AllOf(testing::Field(&SilKit::Experimental::Services::Can::CanErrorFrameTransmitEvent::status,
                                          CanTransmitStatus::Transmitted),
                           testing::Field(&SilKit::Experimental::Services::Can::CanErrorFrameTransmitEvent::userContext,
                                          userContext))))
        .Times(1);

    canController.SendErrorFrame(request, userContext);
}

TEST(Test_CanControllerTrivialSim, send_error_frame_is_ignored_if_controller_is_not_started)
{
    using namespace std::placeholders;

    MockParticipant mockParticipant;
    CanControllerCallbacks callbackProvider;
    SilKit::Config::CanController cfg;

    CanController canController(&mockParticipant, cfg, mockParticipant.GetTimeProvider());
    canController.AddErrorFrameHandler(
        std::bind(&CanControllerCallbacks::ErrorFrameHandler, &callbackProvider, _1, _2));
    canController.AddErrorFrameTransmitHandler(
        std::bind(&CanControllerCallbacks::ErrorFrameTransmitHandler, &callbackProvider, _1, _2));

    EXPECT_CALL(mockParticipant, SendMsg(testing::_, testing::An<const WireCanErrorFrameEvent&>())).Times(0);
    EXPECT_CALL(callbackProvider, ErrorFrameHandler(testing::_, testing::_)).Times(0);
    EXPECT_CALL(callbackProvider, ErrorFrameTransmitHandler(testing::_, testing::_)).Times(0);

    canController.SendErrorFrame({}, nullptr);
}

TEST(Test_CanControllerTrivialSim, frame_with_checksums_handler_is_not_called_after_removal)
{
    using namespace std::placeholders;

    MockParticipant mockParticipant;
    CanControllerCallbacks callbackProvider;
    SilKit::Config::CanController cfg;

    CanController canController(&mockParticipant, cfg, mockParticipant.GetTimeProvider());
    const auto handlerId = canController.AddFrameWithChecksumsHandler(
        std::bind(&CanControllerCallbacks::FrameWithChecksumsHandler, &callbackProvider, _1, _2),
        (SilKit::Services::DirectionMask)SilKit::Services::TransmitDirection::TX);
    canController.RemoveFrameWithChecksumsHandler(handlerId);
    canController.Start();

    EXPECT_CALL(callbackProvider, FrameWithChecksumsHandler(testing::_, testing::_)).Times(0);

    canController.SendFrame(CanFrame{});
}

TEST(Test_CanControllerTrivialSim, receive_can_message_tx_filter2)
{
    using namespace std::placeholders;

    ServiceDescriptor senderAddress{"P1", "N1", "C1", 4};

    MockParticipant mockParticipant;
    CanControllerCallbacks callbackProvider;

    SilKit::Config::CanController cfg;
    CanController canController(&mockParticipant, cfg, mockParticipant.GetTimeProvider());
    canController.AddFrameHandler(std::bind(&CanControllerCallbacks::FrameHandler, &callbackProvider, _1, _2),
                                  (SilKit::Services::DirectionMask)SilKit::Services::TransmitDirection::RX);
    canController.Start();

    CanFrameEvent testFrameEvent{};
    testFrameEvent.frame.canId = 16;
    testFrameEvent.direction = SilKit::Services::TransmitDirection::TX;

    EXPECT_CALL(callbackProvider, FrameHandler(&canController, testFrameEvent)).Times(0);
    EXPECT_CALL(mockParticipant.mockTimeProvider, Now()).Times(1);

    CanController canControllerPlaceholder(&mockParticipant, cfg, mockParticipant.GetTimeProvider());
    canControllerPlaceholder.SetServiceDescriptor(senderAddress);
    canController.SendFrame(testFrameEvent.frame);
}


/*! \brief Ensure that start, stop, sleep, and reset have no effect
 *
 *  Rationale:
 *   ControllerModes are not supported by the CanController. This feature requires
 *   the usage of a proper CanBusSimulator and CanControllerProxies.
 */
TEST(Test_CanControllerTrivialSim, start_stop_sleep_reset)
{
    MockParticipant mockParticipant;
    SilKit::Config::CanController cfg;

    CanController canController(&mockParticipant, cfg, mockParticipant.GetTimeProvider());

    EXPECT_CALL(mockParticipant, SendMsg(A<const IServiceEndpoint*>(), A<const CanSetControllerMode&>())).Times(0);

    canController.Start();
    canController.Stop();
    canController.Sleep();
    canController.Reset();
}

/*! \brief Ensure that SetBaudRate has no effect
*
*  Rationale:
*   BaudRate is not supported by the CanController. This feature requires
*   the usage of a proper CanBusSimulator and CanControllerProxies.
*/
TEST(Test_CanControllerTrivialSim, set_baudrate)
{
    MockParticipant mockParticipant;
    SilKit::Config::CanController cfg;

    CanController canController(&mockParticipant, cfg, mockParticipant.GetTimeProvider());

    EXPECT_CALL(mockParticipant, SendMsg(An<const IServiceEndpoint*>(), A<const CanConfigureBaudrate&>())).Times(0);

    canController.SetBaudRate(3000, 500000, 1000000);
}

TEST(Test_CanControllerTrivialSim, receive_ack)
{
    using namespace std::placeholders;

    MockParticipant mockParticipant;
    CanControllerCallbacks callbackProvider;
    SilKit::Config::CanController cfg;

    CanController canController(&mockParticipant, cfg, mockParticipant.GetTimeProvider());
    canController.SetServiceDescriptor({"p1", "n1", "c1", 8});
    canController.AddFrameTransmitHandler(
        std::bind(&CanControllerCallbacks::FrameTransmitHandler, &callbackProvider, _1, _2));
    canController.Start();

    CanFrame msg{};
    CanFrameTransmitEvent expectedAck{msg.canId, 0ns, CanTransmitStatus::Transmitted, nullptr};

    EXPECT_CALL(callbackProvider,
                FrameTransmitHandler(&canController, CanTransmitAckWithouthTransmitIdMatcher(expectedAck)))
        .Times(2);
    canController.SendFrame(msg);
    canController.SendFrame(msg);
}

TEST(Test_CanControllerTrivialSim, add_remove_handler)
{
    using namespace std::placeholders;

    MockParticipant mockParticipant;
    CanControllerCallbacks callbackProvider;

    CanController canController(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canController.Start();

    const int numHandlers = 10;
    std::vector<HandlerId> handlerIds;
    for (int i = 0; i < numHandlers; i++)
    {
        handlerIds.push_back(canController.AddFrameTransmitHandler(
            std::bind(&CanControllerCallbacks::FrameTransmitHandler, &callbackProvider, _1, _2)));
    }

    CanFrame msg{};
    CanFrameTransmitEvent expectedAck{msg.canId, 0ns, CanTransmitStatus::Transmitted, nullptr};

    EXPECT_CALL(callbackProvider,
                FrameTransmitHandler(&canController, CanTransmitAckWithouthTransmitIdMatcher(expectedAck)))
        .Times(numHandlers);

    canController.SendFrame(msg);
    for (auto&& handlerId : handlerIds)
    {
        canController.RemoveFrameTransmitHandler(handlerId);
    }

    // All handlers removed, no further calls should appear.
    canController.SendFrame(msg);
}

TEST(Test_CanControllerTrivialSim, cancontroller_uses_tracing)
{
    SilKit::Tests::MockTraceSink traceSink;
    Tests::DummyParticipant participant;
    SilKit::Config::CanController cfg;
    const std::chrono::nanoseconds now = 1337ns;

    ON_CALL(participant.mockTimeProvider, Now()).WillByDefault(testing::Return(now));

    CanController controller(&participant, cfg, participant.GetTimeProvider());
    controller.SetServiceDescriptor({"p1", "n1", "c1", 2});
    const auto controllerDescriptor = controller.GetServiceDescriptor();
    controller.AddSink(&traceSink, SilKit::Config::NetworkType::CAN);
    controller.Start();

    WireCanFrame canFrame{};
    WireCanFrameEvent wireCanFrameEvent{};
    wireCanFrameEvent.frame = canFrame;
    wireCanFrameEvent.timestamp = now;
    wireCanFrameEvent.direction = SilKit::Services::TransmitDirection::RX;

    //Send direction
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    EXPECT_CALL(traceSink, Trace(SilKit::Services::TransmitDirection::TX, controllerDescriptor, now,
                                 ToCanFrameEvent(wireCanFrameEvent)))
        .Times(1);
    controller.SendFrame(ToCanFrame(canFrame));

    CanController otherController(&participant, {}, participant.GetTimeProvider());
    otherController.SetServiceDescriptor({"p2", "n1", "c1", 2});

    // Receive direction
    EXPECT_CALL(traceSink, Trace(SilKit::Services::TransmitDirection::RX, controllerDescriptor, now,
                                 ToCanFrameEvent(wireCanFrameEvent)))
        .Times(1);

    controller.ReceiveMsg(&otherController, wireCanFrameEvent);
}

TEST(Test_CanControllerTrivialSim, fail_can_frame_not_started)
{
    MockParticipant mockParticipant;

    ServiceDescriptor senderDescriptor{};
    senderDescriptor.SetParticipantNameAndComputeId("canControllerPlaceholder");
    senderDescriptor.SetServiceId(17);
    SilKit::Config::CanController cfg;

    CanController canController(&mockParticipant, cfg, mockParticipant.GetTimeProvider());
    canController.SetServiceDescriptor(senderDescriptor);

    WireCanFrameEvent testFrameEvent{};
    testFrameEvent.timestamp = 0ns;
    testFrameEvent.userContext = 0;

    EXPECT_CALL(mockParticipant, SendMsg(&canController, testFrameEvent)).Times(0);
    EXPECT_CALL(mockParticipant.mockTimeProvider, Now()).Times(0);

    // controller is not started when sending can frame
    canController.SendFrame(ToCanFrame(testFrameEvent.frame));
}

TEST(Test_CanControllerTrivialSim, sendmsg_distributes_before_txreceive)
{
    using namespace std::placeholders;

    MockParticipant mockParticipant;
    CanControllerCallbacks callbackProvider;
    SilKit::Config::CanController cfg;

    CanController canController(&mockParticipant, cfg, mockParticipant.GetTimeProvider());
    canController.SetServiceDescriptor({"p1", "n1", "c1", 8});
    canController.AddFrameHandler(std::bind(&CanControllerCallbacks::FrameHandler, &callbackProvider, _1, _2));
    canController.AddFrameTransmitHandler(
        std::bind(&CanControllerCallbacks::FrameTransmitHandler, &callbackProvider, _1, _2));
    canController.Start();

    CanFrame msg{};
    CanFrameTransmitEvent expectedAck{msg.canId, 0ns, CanTransmitStatus::Transmitted, nullptr};

    testing::Sequence sequenceRxTx;
    testing::Sequence sequenceRxAck;

    EXPECT_CALL(mockParticipant,
                SendMsg(&canController, AWireCanFrameEventWith(SilKit::Services::TransmitDirection::RX)))
        .InSequence(sequenceRxTx)
        .InSequence(sequenceRxAck);

    EXPECT_CALL(callbackProvider,
                FrameHandler(&canController, ACanFrameEventWith(SilKit::Services::TransmitDirection::TX)))
        .InSequence(sequenceRxTx);

    EXPECT_CALL(callbackProvider,
                FrameTransmitHandler(&canController, CanTransmitAckWithouthTransmitIdMatcher(expectedAck)))
        .InSequence(sequenceRxAck);

    canController.SendFrame(msg);
}

} // anonymous namespace
