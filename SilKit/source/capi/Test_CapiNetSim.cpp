// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "gtest/gtest.h"
#include "gmock/gmock.h"
#include "silkit/capi/SilKit.h"
#include "silkit/experimental/netsim/all.hpp"
#include "core/mock/participant/MockParticipant.hpp"

namespace {
using namespace SilKit::Experimental::NetworkSimulation;

class MockParticipant : public SilKit::Core::Tests::DummyParticipant
{
public:
    MOCK_METHOD(INetworkSimulator*, CreateNetworkSimulator, (), (override));
};

class DummyNetworkSimulator : public SilKit::Experimental::NetworkSimulation::INetworkSimulator
{
public:
    MOCK_METHOD(void, SimulateNetwork,
                (const std::string& networkName, SimulatedNetworkType networkType,
                 std::unique_ptr<ISimulatedNetwork> simulatedNetwork),
                (override));
    MOCK_METHOD(void, Start, (), (override));
};

class MockSimulatedNetwork : public SilKit::Experimental::NetworkSimulation::ISimulatedNetwork
{
public:
    MOCK_METHOD(ISimulatedController*, ProvideSimulatedController, (ControllerDescriptor controllerDescriptor),
                (override));
    MOCK_METHOD(void, SimulatedControllerRemoved, (ControllerDescriptor controllerDescriptor), (override));
    MOCK_METHOD(void, SetEventProducer, (std::unique_ptr<IEventProducer> eventProducer), (override));
};

class MockCanEventProducer : public SilKit::Experimental::NetworkSimulation::Can::ICanEventProducer
{
public:
    MOCK_METHOD(void, Produce,
                (const SilKit::Services::Can::CanFrameEvent& msg,
                 const SilKit::Util::Span<const ControllerDescriptor>& receivers),
                (override));
    MOCK_METHOD(void, Produce,
                (const SilKit::Services::Can::CanFrameTransmitEvent& msg,
                 const SilKit::Util::Span<const ControllerDescriptor>& receivers),
                (override));
    MOCK_METHOD(void, Produce,
                (const SilKit::Services::Can::CanStateChangeEvent& msg,
                 const SilKit::Util::Span<const ControllerDescriptor>& receivers),
                (override));
    MOCK_METHOD(void, Produce,
                (const SilKit::Services::Can::CanErrorStateChangeEvent& msg,
                 const SilKit::Util::Span<const ControllerDescriptor>& receivers),
                (override));
    MOCK_METHOD(void, Produce,
                (const SilKit::Experimental::Services::Can::CanErrorFrameEvent& msg,
                 const SilKit::Util::Span<const ControllerDescriptor>& receivers),
                (override));
    MOCK_METHOD(void, Produce,
                (const SilKit::Experimental::Services::Can::CanErrorCountersChangeEvent& msg,
                 const SilKit::Util::Span<const ControllerDescriptor>& receivers),
                (override));
    MOCK_METHOD(void, Produce,
                (const SilKit::Experimental::Services::Can::CanErrorFrameTransmitEvent& msg,
                 const SilKit::Util::Span<const ControllerDescriptor>& receivers),
                (override));
    MOCK_METHOD(void, Produce,
                (const SilKit::Experimental::Services::Can::CanFrameEventWithChecksums& msg,
                 const SilKit::Util::Span<const ControllerDescriptor>& receivers),
                (override));
};

class MockEthernetEventProducer : public SilKit::Experimental::NetworkSimulation::Ethernet::IEthernetEventProducer
{
public:
    MOCK_METHOD(void, Produce,
                (const SilKit::Services::Ethernet::EthernetFrameEvent& msg,
                 const SilKit::Util::Span<const ControllerDescriptor>& receivers),
                (override));
    MOCK_METHOD(void, Produce,
                (const SilKit::Services::Ethernet::EthernetFrameTransmitEvent& msg,
                 const SilKit::Util::Span<const ControllerDescriptor>& receivers),
                (override));
    MOCK_METHOD(void, Produce,
                (const SilKit::Services::Ethernet::EthernetStateChangeEvent& msg,
                 const SilKit::Util::Span<const ControllerDescriptor>& receivers),
                (override));
    MOCK_METHOD(void, Produce,
                (const SilKit::Services::Ethernet::EthernetBitrateChangeEvent& msg,
                 const SilKit::Util::Span<const ControllerDescriptor>& receivers),
                (override));
};

class MockLinEventProducer : public SilKit::Experimental::NetworkSimulation::Lin::ILinEventProducer
{
public:
    MOCK_METHOD(void, Produce,
                (const SilKit::Services::Lin::LinFrameStatusEvent& msg,
                 const SilKit::Util::Span<const ControllerDescriptor>& receivers),
                (override));
    MOCK_METHOD(void, Produce,
                (const SilKit::Services::Lin::LinSendFrameHeaderRequest& msg,
                 const SilKit::Util::Span<const ControllerDescriptor>& receivers),
                (override));
    MOCK_METHOD(void, Produce,
                (const SilKit::Services::Lin::LinWakeupEvent& msg,
                 const SilKit::Util::Span<const ControllerDescriptor>& receivers),
                (override));
};

class MockFlexRayEventProducer : public SilKit::Experimental::NetworkSimulation::Flexray::IFlexRayEventProducer
{
public:
    MOCK_METHOD(void, Produce,
                (const SilKit::Services::Flexray::FlexrayFrameEvent& msg,
                 const SilKit::Util::Span<const ControllerDescriptor>& receivers),
                (override));
    MOCK_METHOD(void, Produce,
                (const SilKit::Services::Flexray::FlexrayFrameTransmitEvent& msg,
                 const SilKit::Util::Span<const ControllerDescriptor>& receivers),
                (override));
    MOCK_METHOD(void, Produce,
                (const SilKit::Services::Flexray::FlexraySymbolEvent& msg,
                 const SilKit::Util::Span<const ControllerDescriptor>& receivers),
                (override));
    MOCK_METHOD(void, Produce,
                (const SilKit::Services::Flexray::FlexraySymbolTransmitEvent& msg,
                 const SilKit::Util::Span<const ControllerDescriptor>& receivers),
                (override));
    MOCK_METHOD(void, Produce,
                (const SilKit::Services::Flexray::FlexrayCycleStartEvent& msg,
                 const SilKit::Util::Span<const ControllerDescriptor>& receivers),
                (override));
    MOCK_METHOD(void, Produce,
                (const SilKit::Services::Flexray::FlexrayPocStatusEvent& msg,
                 const SilKit::Util::Span<const ControllerDescriptor>& receivers),
                (override));
};

class Test_CapiNetsim : public testing::Test
{
public:
    Test_CapiNetsim()
    {
        mockSimulatedNetwork = std::make_unique<MockSimulatedNetwork>();
    }

protected:
    MockParticipant mockParticipant;
    DummyNetworkSimulator mockNetworkSimulator;
    std::unique_ptr<MockSimulatedNetwork> mockSimulatedNetwork;

    MockCanEventProducer mockCanEventProducer;
    MockEthernetEventProducer mockEthernetEventProducer;
    MockLinEventProducer mockLinEventProducer;
    MockFlexRayEventProducer mockFlexRayEventProducer;
};

TEST_F(Test_CapiNetsim, netsim_nullpointer_params)
{
    SilKit_ReturnCode returnCode;
    auto cMockParticipant = (SilKit_Participant*)&mockParticipant;
    auto cMockNetworkSimulator = (SilKit_Experimental_NetworkSimulator*)&mockNetworkSimulator;

    std::string networkName = "networkName";
    SilKit_Experimental_SimulatedNetworkType networkType = SilKit_NetworkType_CAN;
    auto cMockSimulatedNetwork = (void*)(mockSimulatedNetwork.get());
    SilKit_Experimental_SimulatedNetworkFunctions cSimulatedNetworkFunctions;
    SilKit_Struct_Init(SilKit_Experimental_SimulatedNetworkFunctions, cSimulatedNetworkFunctions);

    SilKit_Experimental_EventReceivers receivers;
    SilKit_Struct_Init(SilKit_Experimental_EventReceivers, receivers);
    auto cMockCanEventProducer = (SilKit_Experimental_CanEventProducer*)&mockCanEventProducer;
    auto cMockEthernetEventProducer = (SilKit_Experimental_EthernetEventProducer*)&mockEthernetEventProducer;
    auto cMockLinEventProducer = (SilKit_Experimental_LinEventProducer*)&mockLinEventProducer;
    auto cMockFlexRayEventProducer = (SilKit_Experimental_FlexRayEventProducer*)&mockFlexRayEventProducer;

    SilKit_CanFrameEvent canFrameEvent;
    SilKit_Struct_Init(SilKit_CanFrameEvent, canFrameEvent);
    SilKit_EthernetFrameEvent ethFrameEvent;
    SilKit_Struct_Init(SilKit_EthernetFrameEvent, ethFrameEvent);
    SilKit_LinFrameStatusEvent linFrameStatusEvent;
    SilKit_Struct_Init(SilKit_LinFrameStatusEvent, linFrameStatusEvent);
    SilKit_FlexrayFrameEvent flexrayFrameEvent;
    SilKit_Struct_Init(SilKit_FlexrayFrameEvent, flexrayFrameEvent);

    // SilKit_Experimental_NetworkSimulator_Create
    returnCode = SilKit_Experimental_NetworkSimulator_Create(&cMockNetworkSimulator, nullptr);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
    returnCode = SilKit_Experimental_NetworkSimulator_Create(nullptr, cMockParticipant);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);

    // SilKit_Experimental_NetworkSimulator_SimulateNetwork
    returnCode = SilKit_Experimental_NetworkSimulator_SimulateNetwork(
        nullptr, networkName.c_str(), networkType, cMockSimulatedNetwork, &cSimulatedNetworkFunctions);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
    returnCode = SilKit_Experimental_NetworkSimulator_SimulateNetwork(
        cMockNetworkSimulator, nullptr, networkType, cMockSimulatedNetwork, &cSimulatedNetworkFunctions);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
    returnCode = SilKit_Experimental_NetworkSimulator_SimulateNetwork(
        cMockNetworkSimulator, networkName.c_str(), networkType, nullptr, &cSimulatedNetworkFunctions);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
    returnCode = SilKit_Experimental_NetworkSimulator_SimulateNetwork(cMockNetworkSimulator, networkName.c_str(),
                                                                      networkType, cMockSimulatedNetwork, nullptr);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);

    // SilKit_Experimental_NetworkSimulator_Start
    returnCode = SilKit_Experimental_NetworkSimulator_Start(nullptr);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);

    // SilKit_Experimental_CanEventProducer_Produce
    returnCode = SilKit_Experimental_CanEventProducer_Produce(nullptr, &canFrameEvent.structHeader, &receivers);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
    returnCode = SilKit_Experimental_CanEventProducer_Produce(cMockCanEventProducer, nullptr, &receivers);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
    returnCode =
        SilKit_Experimental_CanEventProducer_Produce(cMockCanEventProducer, &canFrameEvent.structHeader, nullptr);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);

    // SilKit_Experimental_EthernetEventProducer_Produce
    returnCode = SilKit_Experimental_EthernetEventProducer_Produce(nullptr, &ethFrameEvent.structHeader, &receivers);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
    returnCode = SilKit_Experimental_EthernetEventProducer_Produce(cMockEthernetEventProducer, nullptr, &receivers);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
    returnCode = SilKit_Experimental_EthernetEventProducer_Produce(cMockEthernetEventProducer,
                                                                   &ethFrameEvent.structHeader, nullptr);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);

    // SilKit_Experimental_LinEventProducer_Produce
    returnCode = SilKit_Experimental_LinEventProducer_Produce(nullptr, &linFrameStatusEvent.structHeader, &receivers);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
    returnCode = SilKit_Experimental_LinEventProducer_Produce(cMockLinEventProducer, nullptr, &receivers);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
    returnCode =
        SilKit_Experimental_LinEventProducer_Produce(cMockLinEventProducer, &linFrameStatusEvent.structHeader, nullptr);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);

    // SilKit_Experimental_FlexRayEventProducer_Produce
    returnCode = SilKit_Experimental_FlexRayEventProducer_Produce(nullptr, &flexrayFrameEvent.structHeader, &receivers);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
    returnCode = SilKit_Experimental_FlexRayEventProducer_Produce(cMockFlexRayEventProducer, nullptr, &receivers);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
    returnCode = SilKit_Experimental_FlexRayEventProducer_Produce(cMockFlexRayEventProducer,
                                                                  &flexrayFrameEvent.structHeader, nullptr);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
}

TEST_F(Test_CapiNetsim, netsim_function_mapping)
{
    SilKit_ReturnCode returnCode;
    auto cMockParticipant = (SilKit_Participant*)&mockParticipant;
    auto cMockNetworkSimulator = (SilKit_Experimental_NetworkSimulator*)&mockNetworkSimulator;
    auto cMockSimulatedNetwork = (SilKit_Experimental_SimulatedNetwork*)(mockSimulatedNetwork.get());

    SilKit_Experimental_SimulatedNetworkFunctions cSimulatedNetworkFunctions;
    SilKit_Struct_Init(SilKit_Experimental_SimulatedNetworkFunctions, cSimulatedNetworkFunctions);

    std::string networkName = "networkName";
    SilKit_Experimental_SimulatedNetworkType cNetworkType = SilKit_NetworkType_CAN;
    SimulatedNetworkType networkType = static_cast<SimulatedNetworkType>(cNetworkType);

    // SilKit_Experimental_NetworkSimulator_Create
    EXPECT_CALL(mockParticipant, CreateNetworkSimulator()).Times(testing::Exactly(1));
    returnCode = SilKit_Experimental_NetworkSimulator_Create(&cMockNetworkSimulator, cMockParticipant);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_SUCCESS);

    // SilKit_Experimental_NetworkSimulator_SimulateNetwork -> SimulateNetwork
    cMockNetworkSimulator =
        (SilKit_Experimental_NetworkSimulator*)&mockNetworkSimulator; // Recreate because the mocked SilKit_Experimental_NetworkSimulator_Create invalidated the pointer
    EXPECT_CALL(mockNetworkSimulator, SimulateNetwork(networkName, networkType, testing::_)).Times(testing::Exactly(1));
    returnCode = SilKit_Experimental_NetworkSimulator_SimulateNetwork(
        cMockNetworkSimulator, networkName.c_str(), cNetworkType, cMockSimulatedNetwork, &cSimulatedNetworkFunctions);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_SUCCESS);

    // SilKit_Experimental_NetworkSimulator_Start -> Start
    EXPECT_CALL(mockNetworkSimulator, Start()).Times(testing::Exactly(1));
    returnCode = SilKit_Experimental_NetworkSimulator_Start(cMockNetworkSimulator);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_SUCCESS);
}

TEST_F(Test_CapiNetsim, can_event_producer_produces_error_frames_and_error_counters)
{
    using namespace SilKit::Experimental::Services::Can;

    auto cEventProducer = (SilKit_Experimental_CanEventProducer*)&mockCanEventProducer;

    SilKit_Experimental_ControllerDescriptor controllerDescriptor = 17;
    SilKit_Experimental_EventReceivers receivers;
    SilKit_Struct_Init(SilKit_Experimental_EventReceivers, receivers);
    receivers.numReceivers = 1;
    receivers.controllerDescriptors = &controllerDescriptor;

    const auto hasReceiver = [](const SilKit::Util::Span<const ControllerDescriptor>& cxxReceivers) {
        return cxxReceivers.size() == 1 && cxxReceivers[0] == 17;
    };

    SilKit_Experimental_CanErrorFrameEvent cErrorFrameEvent;
    SilKit_Struct_Init(SilKit_Experimental_CanErrorFrameEvent, cErrorFrameEvent);
    cErrorFrameEvent.timestamp = 42;
    cErrorFrameEvent.errorType = SilKit_Experimental_CanErrorType_AckError;
    cErrorFrameEvent.direction = SilKit_Direction_Send;
    cErrorFrameEvent.errorBitPosition = 33;
    cErrorFrameEvent.errorBitsDominant = 6;
    cErrorFrameEvent.errorBitsRecessive = 8;
    cErrorFrameEvent.errorSide = SilKit_Experimental_CanErrorSide_Tx;
    SilKit_CanFrame cAffectedFrame;
    SilKit_Struct_Init(SilKit_CanFrame, cAffectedFrame);
    cAffectedFrame.id = 0x55;
    cAffectedFrame.dlc = 2;
    uint8_t cAffectedData[2] = {4, 5};
    cAffectedFrame.data = {cAffectedData, 2};
    cErrorFrameEvent.affectedFrame = &cAffectedFrame;

    EXPECT_CALL(
        mockCanEventProducer,
        Produce(testing::Matcher<const CanErrorFrameEvent&>(testing::AllOf(
                    testing::Field(&CanErrorFrameEvent::timestamp, std::chrono::nanoseconds{42}),
                    testing::Field(&CanErrorFrameEvent::errorType, CanErrorType::AckError),
                    testing::Field(&CanErrorFrameEvent::direction, SilKit::Services::TransmitDirection::TX),
                    testing::Field(&CanErrorFrameEvent::errorBitPosition, 33),
                    testing::Field(&CanErrorFrameEvent::errorBitsDominant, 6),
                    testing::Field(&CanErrorFrameEvent::errorBitsRecessive, 8),
                    testing::Field(&CanErrorFrameEvent::errorSide, CanErrorSide::Tx),
                    testing::Field(&CanErrorFrameEvent::affectedFrame,
                                   testing::AllOf(testing::Field(&SilKit::Services::Can::CanFrame::canId, 0x55u),
                                                  testing::Field(&SilKit::Services::Can::CanFrame::dlc, 2))))),
                testing::Truly(hasReceiver)))
        .Times(1);
    EXPECT_EQ(SilKit_Experimental_CanEventProducer_Produce(cEventProducer, &cErrorFrameEvent.structHeader, &receivers),
              SilKit_ReturnCode_SUCCESS);

    SilKit_CanFrame cFrame;
    SilKit_Struct_Init(SilKit_CanFrame, cFrame);
    cFrame.id = 0x321;
    SilKit_CanFrameEvent cFrameEvent;
    SilKit_Struct_Init(SilKit_CanFrameEvent, cFrameEvent);
    cFrameEvent.timestamp = 44;
    cFrameEvent.frame = &cFrame;
    cFrameEvent.direction = SilKit_Direction_Receive;
    SilKit_Experimental_CanFrameEventWithChecksums cFrameEventWithChecksums;
    SilKit_Struct_Init(SilKit_Experimental_CanFrameEventWithChecksums, cFrameEventWithChecksums);
    cFrameEventWithChecksums.frameEvent = &cFrameEvent;
    cFrameEventWithChecksums.crc = 0x1abcd;
    cFrameEventWithChecksums.sbc = 3;

    const auto hasChecksums = [](const CanFrameEventWithChecksums& event) {
        return event.frameEvent.timestamp == std::chrono::nanoseconds{44} && event.frameEvent.frame.canId == 0x321
               && event.frameEvent.direction == SilKit::Services::TransmitDirection::RX
               && event.checksums.crc == 0x1abcd && event.checksums.sbc == 3;
    };
    EXPECT_CALL(mockCanEventProducer,
                Produce(testing::Matcher<const CanFrameEventWithChecksums&>(testing::Truly(hasChecksums)),
                        testing::Truly(hasReceiver)))
        .Times(1);
    EXPECT_EQ(SilKit_Experimental_CanEventProducer_Produce(cEventProducer, &cFrameEventWithChecksums.structHeader,
                                                           &receivers),
              SilKit_ReturnCode_SUCCESS);

    // The frame event is required
    cFrameEventWithChecksums.frameEvent = nullptr;
    EXPECT_EQ(SilKit_Experimental_CanEventProducer_Produce(cEventProducer, &cFrameEventWithChecksums.structHeader,
                                                           &receivers),
              SilKit_ReturnCode_BADPARAMETER);

    SilKit_Experimental_CanErrorFrameTransmitEvent cErrorFrameTransmitEvent;
    SilKit_Struct_Init(SilKit_Experimental_CanErrorFrameTransmitEvent, cErrorFrameTransmitEvent);
    cErrorFrameTransmitEvent.timestamp = 43;
    cErrorFrameTransmitEvent.status = SilKit_CanTransmitStatus_Transmitted;
    cErrorFrameTransmitEvent.userContext = reinterpret_cast<void*>(0x2076);

    EXPECT_CALL(mockCanEventProducer,
                Produce(testing::Matcher<const CanErrorFrameTransmitEvent&>(testing::AllOf(
                            testing::Field(&CanErrorFrameTransmitEvent::timestamp, std::chrono::nanoseconds{43}),
                            testing::Field(&CanErrorFrameTransmitEvent::status,
                                           SilKit::Services::Can::CanTransmitStatus::Transmitted),
                            testing::Field(&CanErrorFrameTransmitEvent::userContext, reinterpret_cast<void*>(0x2076)))),
                        testing::Truly(hasReceiver)))
        .Times(1);
    EXPECT_EQ(SilKit_Experimental_CanEventProducer_Produce(cEventProducer, &cErrorFrameTransmitEvent.structHeader,
                                                           &receivers),
              SilKit_ReturnCode_SUCCESS);

    SilKit_Experimental_CanErrorCountersChangeEvent cErrorCountersChangeEvent;
    SilKit_Struct_Init(SilKit_Experimental_CanErrorCountersChangeEvent, cErrorCountersChangeEvent);
    cErrorCountersChangeEvent.timestamp = 43;
    cErrorCountersChangeEvent.transmitErrorCount = 136;
    cErrorCountersChangeEvent.receiveErrorCount = 1;
    cErrorCountersChangeEvent.lastTransmitErrorCount = 128;
    cErrorCountersChangeEvent.lastReceiveErrorCount = 0;

    EXPECT_CALL(mockCanEventProducer,
                Produce(testing::Matcher<const CanErrorCountersChangeEvent&>(testing::AllOf(
                            testing::Field(&CanErrorCountersChangeEvent::timestamp, std::chrono::nanoseconds{43}),
                            testing::Field(&CanErrorCountersChangeEvent::transmitErrorCount, 136u),
                            testing::Field(&CanErrorCountersChangeEvent::receiveErrorCount, 1u),
                            testing::Field(&CanErrorCountersChangeEvent::lastTransmitErrorCount, 128u),
                            testing::Field(&CanErrorCountersChangeEvent::lastReceiveErrorCount, 0u))),
                        testing::Truly(hasReceiver)))
        .Times(1);
    EXPECT_EQ(SilKit_Experimental_CanEventProducer_Produce(cEventProducer, &cErrorCountersChangeEvent.structHeader,
                                                           &receivers),
              SilKit_ReturnCode_SUCCESS);
}

} // namespace
