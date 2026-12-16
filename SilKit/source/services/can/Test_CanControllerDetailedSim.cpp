// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include <chrono>
#include <functional>
#include <string>

#include "gtest/gtest.h"
#include "gmock/gmock.h"

#include "core/mock/participant/MockParticipant.hpp"

#include "services/can/CanController.hpp"
#include "services/can/CanDatatypesUtils.hpp"

namespace {

using namespace std::chrono_literals;

using ::testing::Return;
using ::testing::A;
using ::testing::An;
using ::testing::_;
using ::testing::InSequence;
using ::testing::NiceMock;

using namespace SilKit::Core;
using namespace SilKit::Services::Can;

using ::SilKit::Core::Tests::DummyParticipant;


class MockParticipant : public DummyParticipant
{
public:
    MOCK_METHOD(void, SendMsg, (const IServiceEndpoint*, const WireCanFrameEvent&), (override));
    MOCK_METHOD(void, SendMsg, (const IServiceEndpoint*, const std::string&, const WireCanFrameEvent&), (override));
    MOCK_METHOD(void, SendMsg, (const IServiceEndpoint*, const std::string&, const CanFrameTransmitEvent&), (override));
    MOCK_METHOD(void, SendMsg, (const IServiceEndpoint*, const std::string&, const CanConfigureBaudrate&), (override));
    MOCK_METHOD(void, SendMsg, (const IServiceEndpoint*, const std::string&, const CanSetControllerMode&), (override));
    MOCK_METHOD(void, SendMsg, (const IServiceEndpoint*, const std::string&, const CanConfigureTransmitQueue&),
                (override));
    MOCK_METHOD(void, SendMsg, (const IServiceEndpoint*, const std::string&, const WireCanErrorFrameRequest&),
                (override));
};

class CanControllerCallbacks
{
public:
    MOCK_METHOD2(FrameHandler, void(ICanController*, CanFrameEvent));
    MOCK_METHOD2(StateChangeHandler, void(ICanController*, CanStateChangeEvent));
    MOCK_METHOD2(ErrorStateChangeHandler, void(ICanController*, CanErrorStateChangeEvent));
    MOCK_METHOD2(FrameTransmitHandler, void(ICanController*, CanFrameTransmitEvent));
    MOCK_METHOD2(ErrorFrameHandler, void(ICanController*, SilKit::Experimental::Services::Can::CanErrorFrameEvent));
    MOCK_METHOD2(ErrorFrameTransmitHandler,
                 void(ICanController*, SilKit::Experimental::Services::Can::CanErrorFrameTransmitEvent));
    MOCK_METHOD2(FrameWithChecksumsHandler,
                 void(ICanController*, SilKit::Experimental::Services::Can::CanFrameEventWithChecksums));
    MOCK_METHOD2(ErrorCountersChangeHandler,
                 void(ICanController*, SilKit::Experimental::Services::Can::CanErrorCountersChangeEvent));
};

const std::string netsimName = "bussim";

TEST(Test_CanControllerDetailedSim, send_can_message)
{
    MockParticipant mockParticipant;
    CanController canController(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canController.SetDetailedBehavior({netsimName, "n1", "c1", 8});
    canController.SetServiceDescriptor({"p1", "n1", "c1", 8});

    WireCanFrameEvent testFrameEvent{};

    EXPECT_CALL(mockParticipant, SendMsg(&canController, netsimName, testFrameEvent)).Times(1);

    canController.SendFrame(ToCanFrame(testFrameEvent.frame));
}

TEST(Test_CanControllerDetailedSim, receive_can_message)
{
    using namespace std::placeholders;

    ServiceDescriptor busSimAddress{netsimName, "n1", "c1", 8};

    MockParticipant mockParticipant;
    CanControllerCallbacks callbackProvider;

    CanController canController(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canController.SetDetailedBehavior(busSimAddress);
    canController.SetServiceDescriptor({"p1", "n1", "c1", 8});
    canController.AddFrameHandler(std::bind(&CanControllerCallbacks::FrameHandler, &callbackProvider, _1, _2));

    WireCanFrameEvent testFrameEvent{};
    testFrameEvent.direction = SilKit::Services::TransmitDirection::RX;

    EXPECT_CALL(callbackProvider, FrameHandler(&canController, ToCanFrameEvent(testFrameEvent))).Times(1);

    CanController canControllerFrom(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canControllerFrom.SetServiceDescriptor(busSimAddress);

    canController.ReceiveMsg(&canControllerFrom, testFrameEvent);
}

TEST(Test_CanControllerDetailedSim, start_stop_sleep_reset)
{
    MockParticipant mockParticipant;

    CanController canController(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canController.SetDetailedBehavior({netsimName, "n1", "c1", 8});
    canController.SetServiceDescriptor({"p1", "n1", "c1", 8});

    CanSetControllerMode startCommand = {{0, 0}, CanControllerState::Started};
    CanSetControllerMode stopCommand = {{0, 0}, CanControllerState::Stopped};
    CanSetControllerMode sleepCommand = {{0, 0}, CanControllerState::Sleep};
    CanSetControllerMode resetCommand = {{1, 1}, CanControllerState::Uninit};

    EXPECT_CALL(mockParticipant, SendMsg(&canController, netsimName, startCommand)).Times(1);
    EXPECT_CALL(mockParticipant, SendMsg(&canController, netsimName, stopCommand)).Times(1);
    EXPECT_CALL(mockParticipant, SendMsg(&canController, netsimName, sleepCommand)).Times(1);
    EXPECT_CALL(mockParticipant, SendMsg(&canController, netsimName, resetCommand)).Times(1);

    canController.Start();
    canController.Stop();
    canController.Sleep();
    canController.Reset();
}

TEST(Test_CanControllerDetailedSim, set_baudrate)
{
    MockParticipant mockParticipant;

    CanController canController(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canController.SetDetailedBehavior({netsimName, "n1", "c1", 8});
    canController.SetServiceDescriptor({"p1", "n1", "c1", 8});

    CanConfigureBaudrate baudrate1 = {3000, 0, 0};
    CanConfigureBaudrate baudrate2 = {3000, 500000, 0};

    EXPECT_CALL(mockParticipant, SendMsg(&canController, netsimName, baudrate1)).Times(1);
    EXPECT_CALL(mockParticipant, SendMsg(&canController, netsimName, baudrate2)).Times(1);

    canController.SetBaudRate(baudrate1.baudRate, baudrate1.fdBaudRate, baudrate1.xlBaudRate);
    canController.SetBaudRate(baudrate2.baudRate, baudrate2.fdBaudRate, baudrate2.xlBaudRate);
}

TEST(Test_CanControllerDetailedSim, receive_new_controller_state)
{
    using namespace std::placeholders;

    ServiceDescriptor busSimAddress{netsimName, "n1", "c1", 8};

    MockParticipant mockParticipant;

    CanController canController(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canController.SetDetailedBehavior(busSimAddress);
    canController.SetServiceDescriptor({"p1", "n1", "c1", 8});

    CanControllerCallbacks callbackProvider;
    canController.AddStateChangeHandler(
        std::bind(&CanControllerCallbacks::StateChangeHandler, &callbackProvider, _1, _2));
    canController.AddErrorStateChangeHandler(
        std::bind(&CanControllerCallbacks::ErrorStateChangeHandler, &callbackProvider, _1, _2));

    EXPECT_CALL(callbackProvider,
                StateChangeHandler(&canController, CanStateChangeEvent{0ns, CanControllerState::Started}))
        .Times(1);

    EXPECT_CALL(callbackProvider,
                ErrorStateChangeHandler(&canController, CanErrorStateChangeEvent{0ns, CanErrorState::ErrorActive}))
        .Times(1);

    CanControllerStatus controllerStatus{};

    CanController canControllerFrom(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canControllerFrom.SetServiceDescriptor(busSimAddress);

    // should not trigger a callback
    controllerStatus.controllerState = CanControllerState::Uninit;
    controllerStatus.errorState = CanErrorState::NotAvailable;
    canController.ReceiveMsg(&canControllerFrom, controllerStatus);

    // only stateChanged should be called
    controllerStatus.controllerState = CanControllerState::Started;
    controllerStatus.errorState = CanErrorState::NotAvailable;
    canController.ReceiveMsg(&canControllerFrom, controllerStatus);

    // only errorStateChanged should be called
    controllerStatus.controllerState = CanControllerState::Started;
    controllerStatus.errorState = CanErrorState::ErrorActive;
    canController.ReceiveMsg(&canControllerFrom, controllerStatus);
}

TEST(Test_CanControllerDetailedSim, send_can_message_with_transmit_options)
{
    MockParticipant mockParticipant;
    CanController canController(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canController.SetDetailedBehavior({netsimName, "n1", "c1", 8});
    canController.SetServiceDescriptor({"p1", "n1", "c1", 8});

    WireCanFrameEvent oneShotFrameEvent{};
    oneShotFrameEvent.frame.canId = 0x12;
    oneShotFrameEvent.userContext = (void*)3;
    oneShotFrameEvent.maxTransmitAttempts = 1;

    EXPECT_CALL(mockParticipant, SendMsg(&canController, netsimName, oneShotFrameEvent)).Times(1);

    SilKit::Experimental::Services::Can::CanTransmitOptions transmitOptions{};
    transmitOptions.maxTransmitAttempts = 1;
    canController.SendFrame(ToCanFrame(oneShotFrameEvent.frame), transmitOptions, (void*)3);
}

TEST(Test_CanControllerDetailedSim, set_transmit_queue_configuration)
{
    MockParticipant mockParticipant;

    CanController canController(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canController.SetDetailedBehavior({netsimName, "n1", "c1", 8});
    canController.SetServiceDescriptor({"p1", "n1", "c1", 8});

    CanConfigureTransmitQueue configuration{SilKit::Experimental::Services::Can::CanTransmitQueueMode::Fifo, 5};

    EXPECT_CALL(mockParticipant, SendMsg(&canController, netsimName, configuration)).Times(1);

    canController.SetTransmitQueueConfiguration(configuration);
}

TEST(Test_CanControllerDetailedSim, transmit_queue_configuration_is_not_sent_without_network_simulator)
{
    MockParticipant mockParticipant;

    CanController canController(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canController.SetServiceDescriptor({"p1", "n1", "c1", 8});

    EXPECT_CALL(mockParticipant, SendMsg(_, _, A<const CanConfigureTransmitQueue&>())).Times(0);

    canController.SetTransmitQueueConfiguration({SilKit::Experimental::Services::Can::CanTransmitQueueMode::Fifo, 5});
}

TEST(Test_CanControllerDetailedSim, receive_can_message_with_checksums)
{
    using namespace std::placeholders;
    ServiceDescriptor busSimAddress{netsimName, "n1", "c1", 8};

    MockParticipant mockParticipant;

    CanController canController(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canController.SetDetailedBehavior(busSimAddress);
    canController.SetServiceDescriptor({"p1", "n1", "c1", 8});

    CanControllerCallbacks callbackProvider;
    const auto handlerId = canController.AddFrameWithChecksumsHandler(
        std::bind(&CanControllerCallbacks::FrameWithChecksumsHandler, &callbackProvider, _1, _2),
        (SilKit::Services::DirectionMask)SilKit::Services::TransmitDirection::RX);
    canController.AddFrameHandler(std::bind(&CanControllerCallbacks::FrameHandler, &callbackProvider, _1, _2),
                                  (SilKit::Services::DirectionMask)SilKit::Services::TransmitDirection::RX);

    WireCanFrameEvent rxFrame{};
    rxFrame.frame.canId = 16;
    rxFrame.direction = SilKit::Services::TransmitDirection::RX;
    rxFrame.checksums = {0x1abcd, 0, 0x5, 1, 0};
    WireCanFrameEvent txFrame = rxFrame;
    txFrame.direction = SilKit::Services::TransmitDirection::TX;

    const SilKit::Experimental::Services::Can::CanFrameEventWithChecksums expected{ToCanFrameEvent(rxFrame),
                                                                                   rxFrame.checksums};
    EXPECT_CALL(callbackProvider, FrameWithChecksumsHandler(&canController, expected)).Times(1);
    // The plain frame handler is still called
    EXPECT_CALL(callbackProvider, FrameHandler(&canController, ToCanFrameEvent(rxFrame))).Times(1);

    CanController canControllerFrom(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canControllerFrom.SetServiceDescriptor(busSimAddress);
    canController.ReceiveMsg(&canControllerFrom, rxFrame);
    // Filtered by the direction mask
    canController.ReceiveMsg(&canControllerFrom, txFrame);

    // A removed handler is not called anymore
    canController.RemoveFrameWithChecksumsHandler(handlerId);
    EXPECT_CALL(callbackProvider, FrameHandler(&canController, ToCanFrameEvent(rxFrame))).Times(1);
    canController.ReceiveMsg(&canControllerFrom, rxFrame);
}

TEST(Test_CanControllerDetailedSim, send_error_frame)
{
    using SilKit::Experimental::Services::Can::CanErrorSide;
    using SilKit::Experimental::Services::Can::CanErrorType;
    MockParticipant mockParticipant;

    CanController canController(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canController.SetDetailedBehavior({netsimName, "n1", "c1", 8});
    canController.SetServiceDescriptor({"p1", "n1", "c1", 8});

    auto* userContext = reinterpret_cast<void*>(0x2076);
    WireCanErrorFrameRequest request{{CanErrorType::FormError, CanErrorSide::Rx, 12, 6, 8}, userContext};

    EXPECT_CALL(mockParticipant, SendMsg(&canController, netsimName, request)).Times(1);

    canController.SendErrorFrame(request.errorFrame, userContext);
}

TEST(Test_CanControllerDetailedSim, error_frame_is_not_sent_without_network_simulator)
{
    MockParticipant mockParticipant;

    CanController canController(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canController.SetServiceDescriptor({"p1", "n1", "c1", 8});

    EXPECT_CALL(mockParticipant, SendMsg(_, _, A<const WireCanErrorFrameRequest&>())).Times(0);

    canController.SendErrorFrame({}, nullptr);
}

TEST(Test_CanControllerDetailedSim, receive_error_frame_transmit_event)
{
    using namespace std::placeholders;
    ServiceDescriptor busSimAddress{netsimName, "n1", "c1", 8};

    MockParticipant mockParticipant;

    CanController canController(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canController.SetDetailedBehavior(busSimAddress);
    canController.SetServiceDescriptor({"p1", "n1", "c1", 8});

    CanControllerCallbacks callbackProvider;
    const auto handlerId = canController.AddErrorFrameTransmitHandler(
        std::bind(&CanControllerCallbacks::ErrorFrameTransmitHandler, &callbackProvider, _1, _2));

    WireCanErrorFrameTransmitEvent transmitEvent{2ms, CanTransmitStatus::Transmitted, reinterpret_cast<void*>(0x2076)};

    EXPECT_CALL(callbackProvider, ErrorFrameTransmitHandler(&canController, transmitEvent)).Times(1);

    CanController canControllerFrom(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canControllerFrom.SetServiceDescriptor(busSimAddress);
    canController.ReceiveMsg(&canControllerFrom, transmitEvent);

    // Only the network simulator reports the result of an error frame request
    CanController otherController(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    otherController.SetServiceDescriptor({"p2", "n1", "c1", 8});
    canController.ReceiveMsg(&otherController, transmitEvent);

    // A removed handler is not called anymore
    canController.RemoveErrorFrameTransmitHandler(handlerId);
    canController.ReceiveMsg(&canControllerFrom, transmitEvent);
}

TEST(Test_CanControllerDetailedSim, receive_error_frames_and_error_counters)
{
    using namespace std::placeholders;
    using SilKit::Experimental::Services::Can::CanErrorType;
    ServiceDescriptor busSimAddress{netsimName, "n1", "c1", 8};

    MockParticipant mockParticipant;

    CanController canController(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canController.SetDetailedBehavior(busSimAddress);
    canController.SetServiceDescriptor({"p1", "n1", "c1", 8});

    CanControllerCallbacks callbackProvider;
    canController.AddErrorFrameHandler(
        std::bind(&CanControllerCallbacks::ErrorFrameHandler, &callbackProvider, _1, _2));
    canController.AddErrorCountersChangeHandler(
        std::bind(&CanControllerCallbacks::ErrorCountersChangeHandler, &callbackProvider, _1, _2));

    std::vector<uint8_t> affectedPayload{1, 2, 3};
    CanFrame affectedFrame{};
    affectedFrame.canId = 0x123;
    affectedFrame.dlc = 3;
    affectedFrame.dataField = affectedPayload;

    WireCanErrorFrameEvent errorFrame{1ms,
                                      CanErrorType::AckError,
                                      SilKit::Services::TransmitDirection::TX,
                                      33,
                                      6,
                                      8,
                                      SilKit::Experimental::Services::Can::CanErrorSide::Tx,
                                      MakeWireCanFrame(affectedFrame)};
    WireCanErrorCountersChangeEvent errorCounters{1ms, 8, 0, 0, 0};

    // The handler gets the error side and the affected frame, including its payload
    EXPECT_CALL(callbackProvider, ErrorFrameHandler(&canController, ToCanErrorFrameEvent(errorFrame))).Times(1);
    EXPECT_CALL(callbackProvider, ErrorCountersChangeHandler(&canController, errorCounters)).Times(1);

    CanController canControllerFrom(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canControllerFrom.SetServiceDescriptor(busSimAddress);

    // Without a change, the counters are 0
    EXPECT_EQ(canController.GetErrorCounters().transmitErrorCount, 0u);

    canController.ReceiveMsg(&canControllerFrom, errorFrame);
    canController.ReceiveMsg(&canControllerFrom, errorCounters);

    // The controller remembers the counters of the last change
    EXPECT_EQ(canController.GetErrorCounters().transmitErrorCount, 8u);
    EXPECT_EQ(canController.GetErrorCounters().receiveErrorCount, 0u);

    // Only the network simulator reports error frames and error counters
    CanController otherController(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    otherController.SetServiceDescriptor({"p2", "n1", "c1", 8});
    canController.ReceiveMsg(&otherController, errorFrame);
    canController.ReceiveMsg(&otherController, errorCounters);
}

TEST(Test_CanControllerDetailedSim, receive_transmit_failed_and_invalid_frame_with_default_mask)
{
    using namespace std::placeholders;
    ServiceDescriptor busSimAddress{netsimName, "n1", "c1", 8};

    MockParticipant mockParticipant;

    CanController canController(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canController.SetDetailedBehavior(busSimAddress);
    canController.SetServiceDescriptor({"p1", "n1", "c1", 8});

    CanControllerCallbacks callbackProvider;
    canController.AddFrameTransmitHandler(
        std::bind(&CanControllerCallbacks::FrameTransmitHandler, &callbackProvider, _1, _2));

    CanFrameTransmitEvent failed{0x12, 1ms, CanTransmitStatus::TransmitFailed, (void*)1};
    CanFrameTransmitEvent invalid{0x13, 2ms, CanTransmitStatus::InvalidFrame, (void*)2};

    EXPECT_CALL(callbackProvider, FrameTransmitHandler(&canController, failed)).Times(1);
    EXPECT_CALL(callbackProvider, FrameTransmitHandler(&canController, invalid)).Times(1);

    CanController canControllerFrom(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canControllerFrom.SetServiceDescriptor(busSimAddress);

    canController.ReceiveMsg(&canControllerFrom, failed);
    canController.ReceiveMsg(&canControllerFrom, invalid);
}

TEST(Test_CanControllerDetailedSim, receive_ack)
{
    using namespace std::placeholders;
    ServiceDescriptor busSimAddress{netsimName, "n1", "c1", 8};

    MockParticipant mockParticipant;

    CanController canController(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canController.SetDetailedBehavior(busSimAddress);
    canController.SetServiceDescriptor({"p1", "n1", "c1", 8});

    CanControllerCallbacks callbackProvider;
    canController.AddFrameTransmitHandler(
        std::bind(&CanControllerCallbacks::FrameTransmitHandler, &callbackProvider, _1, _2));

    CanFrame msg{};

    CanFrameTransmitEvent ack1{msg.canId, 0ns, CanTransmitStatus::Transmitted, (void*)1};
    CanFrameTransmitEvent ack2{msg.canId, 0ns, CanTransmitStatus::Transmitted, (void*)2};

    EXPECT_CALL(callbackProvider, FrameTransmitHandler(&canController, ack1)).Times(1);
    EXPECT_CALL(callbackProvider, FrameTransmitHandler(&canController, ack2)).Times(1);

    CanController canControllerFrom(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canControllerFrom.SetServiceDescriptor(busSimAddress);

    canController.ReceiveMsg(&canControllerFrom, ack1);
    canController.ReceiveMsg(&canControllerFrom, ack2);
}

/*! \brief Ensure that the proxy does not generate an Ack
*
*  Rationale:
*   CanTransmitAcknowledges are generated by a network simulator. Therefore,
*   the controller proxies must not generate acks on their own.
*/
TEST(Test_CanControllerDetailedSim, must_not_generate_ack)
{
    using namespace std::placeholders;

    ServiceDescriptor controllerAddress{"P1", "N1", "C1", 8};
    ServiceDescriptor busSimAddress{"P2", "N1", "C1", 8};

    MockParticipant mockParticipant;
    CanControllerCallbacks callbackProvider;

    CanController canController(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canController.SetDetailedBehavior(busSimAddress);
    canController.SetServiceDescriptor(controllerAddress);

    WireCanFrameEvent msg{};
    EXPECT_CALL(mockParticipant, SendMsg(An<const IServiceEndpoint*>(), netsimName, A<const CanFrameTransmitEvent&>()))
        .Times(0);

    CanController canControllerFrom(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canControllerFrom.SetServiceDescriptor(busSimAddress);

    canController.ReceiveMsg(&canControllerFrom, msg);
}

// The controller switches to the detailed simulation once a network simulator of its own network appears, and falls
// back to the trivial simulation once it leaves. Network simulators of other networks are ignored.
TEST(Test_CanControllerDetailedSim, network_simulator_of_own_network_toggles_detailed_and_trivial_simulation)
{
    using namespace std::placeholders;

    MockParticipant mockParticipant;
    CanControllerCallbacks callbackProvider;
    SilKit::Core::Discovery::ServiceDiscoveryHandler discoveryHandler;
    EXPECT_CALL(mockParticipant.mockServiceDiscovery, RegisterServiceDiscoveryHandler(_))
        .WillOnce(::testing::SaveArg<0>(&discoveryHandler));

    CanController canController(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canController.SetServiceDescriptor({"p1", "n1", "c1", 8});
    canController.RegisterServiceDiscovery();
    ASSERT_TRUE(discoveryHandler);
    canController.AddFrameTransmitHandler(
        std::bind(&CanControllerCallbacks::FrameTransmitHandler, &callbackProvider, _1, _2));

    // Started in the trivial simulation, so the controller sends on its own while no network simulator is present
    canController.Start();

    ServiceDescriptor netsimLink{netsimName, "n1", "n1", 9};
    netsimLink.SetServiceType(ServiceType::Link);
    ServiceDescriptor otherNetsimLink{netsimName, "n2", "n2", 10};
    otherNetsimLink.SetServiceType(ServiceType::Link);

    using EventType = SilKit::Core::Discovery::ServiceDiscoveryEvent::Type;
    const auto frame = ToCanFrame(WireCanFrameEvent{}.frame);

    {
        InSequence seq;

        // Trivial: a network simulator of another network is ignored
        EXPECT_CALL(mockParticipant, SendMsg(&canController, A<const WireCanFrameEvent&>())).Times(1);
        EXPECT_CALL(callbackProvider, FrameTransmitHandler(&canController, _)).Times(1);
        // Detailed: the frame goes to the network simulator, which is responsible for the acknowledgement
        EXPECT_CALL(mockParticipant, SendMsg(&canController, netsimName, A<const WireCanFrameEvent&>())).Times(1);
        // Trivial again: the controller broadcasts the frame and acknowledges it on its own
        EXPECT_CALL(mockParticipant, SendMsg(&canController, A<const WireCanFrameEvent&>())).Times(1);
        EXPECT_CALL(callbackProvider, FrameTransmitHandler(&canController, _)).Times(1);
    }

    discoveryHandler(EventType::ServiceCreated, otherNetsimLink);
    canController.SendFrame(frame);

    discoveryHandler(EventType::ServiceCreated, netsimLink);
    canController.SendFrame(frame);

    // The network simulator of another network leaving does not matter
    discoveryHandler(EventType::ServiceRemoved, otherNetsimLink);
    discoveryHandler(EventType::ServiceRemoved, netsimLink);
    canController.SendFrame(frame);
}

// In the detailed simulation, status updates and acknowledgements from anyone but the network simulator are
// dropped.
TEST(Test_CanControllerDetailedSim, reject_messages_not_from_network_simulator)
{
    using namespace std::placeholders;

    MockParticipant mockParticipant;
    CanControllerCallbacks callbackProvider;

    CanController canController(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canController.SetDetailedBehavior({netsimName, "n1", "c1", 8});
    canController.SetServiceDescriptor({"p1", "n1", "c1", 8});
    canController.AddStateChangeHandler(
        std::bind(&CanControllerCallbacks::StateChangeHandler, &callbackProvider, _1, _2));
    canController.AddFrameTransmitHandler(
        std::bind(&CanControllerCallbacks::FrameTransmitHandler, &callbackProvider, _1, _2));

    EXPECT_CALL(callbackProvider, StateChangeHandler(_, _)).Times(0);
    EXPECT_CALL(callbackProvider, FrameTransmitHandler(_, _)).Times(0);

    CanController otherController(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    otherController.SetServiceDescriptor({"p2", "n1", "c1", 8});

    CanControllerStatus controllerStatus{};
    controllerStatus.controllerState = CanControllerState::Started;
    canController.ReceiveMsg(&otherController, controllerStatus);
    canController.ReceiveMsg(&otherController, CanFrameTransmitEvent{});
}

// Removed handlers are no longer called, and removing unknown handlers does not throw.
TEST(Test_CanControllerDetailedSim, removed_handlers_are_not_called)
{
    using namespace std::placeholders;

    ServiceDescriptor busSimAddress{netsimName, "n1", "c1", 8};

    MockParticipant mockParticipant;
    CanControllerCallbacks callbackProvider;

    CanController canController(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canController.SetDetailedBehavior(busSimAddress);
    canController.SetServiceDescriptor({"p1", "n1", "c1", 8});

    const auto frameHandlerId =
        canController.AddFrameHandler(std::bind(&CanControllerCallbacks::FrameHandler, &callbackProvider, _1, _2));
    const auto stateChangeHandlerId = canController.AddStateChangeHandler(
        std::bind(&CanControllerCallbacks::StateChangeHandler, &callbackProvider, _1, _2));
    const auto errorStateChangeHandlerId = canController.AddErrorStateChangeHandler(
        std::bind(&CanControllerCallbacks::ErrorStateChangeHandler, &callbackProvider, _1, _2));
    const auto frameTransmitHandlerId = canController.AddFrameTransmitHandler(
        std::bind(&CanControllerCallbacks::FrameTransmitHandler, &callbackProvider, _1, _2));

    canController.RemoveFrameHandler(frameHandlerId);
    canController.RemoveStateChangeHandler(stateChangeHandlerId);
    canController.RemoveErrorStateChangeHandler(errorStateChangeHandlerId);
    canController.RemoveFrameTransmitHandler(frameTransmitHandlerId);

    EXPECT_CALL(callbackProvider, FrameHandler(_, _)).Times(0);
    EXPECT_CALL(callbackProvider, StateChangeHandler(_, _)).Times(0);
    EXPECT_CALL(callbackProvider, ErrorStateChangeHandler(_, _)).Times(0);
    EXPECT_CALL(callbackProvider, FrameTransmitHandler(_, _)).Times(0);

    CanController canControllerFrom(&mockParticipant, {}, mockParticipant.GetTimeProvider());
    canControllerFrom.SetServiceDescriptor(busSimAddress);

    WireCanFrameEvent frameEvent{};
    frameEvent.direction = SilKit::Services::TransmitDirection::RX;
    canController.ReceiveMsg(&canControllerFrom, frameEvent);

    CanControllerStatus controllerStatus{};
    controllerStatus.controllerState = CanControllerState::Started;
    controllerStatus.errorState = CanErrorState::ErrorActive;
    canController.ReceiveMsg(&canControllerFrom, controllerStatus);

    canController.ReceiveMsg(&canControllerFrom, CanFrameTransmitEvent{});

    // Removing unknown handlers only warns
    EXPECT_NO_THROW(canController.RemoveFrameHandler(frameHandlerId));
    EXPECT_NO_THROW(canController.RemoveStateChangeHandler(stateChangeHandlerId));
    EXPECT_NO_THROW(canController.RemoveErrorStateChangeHandler(errorStateChangeHandlerId));
    EXPECT_NO_THROW(canController.RemoveFrameTransmitHandler(frameTransmitHandlerId));
}

} // anonymous namespace
