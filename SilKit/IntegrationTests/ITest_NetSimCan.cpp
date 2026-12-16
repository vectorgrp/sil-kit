// SPDX-FileCopyrightText: 2024 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "ITest_NetSim.hpp"
#include "silkit/services/can/all.hpp"
#include "silkit/experimental/services/can/CanControllerExtensions.hpp"

namespace {

using namespace std::chrono_literals;

using namespace SilKit::Tests;
using namespace SilKit::Config;
using namespace SilKit::Services;
using namespace SilKit::Experimental::NetworkSimulation;

using namespace SilKit::Services::Can;
using namespace SilKit::Experimental::NetworkSimulation::Can;


struct ITest_NetSimCan : ITest_NetSim
{
    void SendCanFrames(std::chrono::nanoseconds now, ICanController* controller, std::atomic_uint& sendCount)
    {
        std::array<uint8_t, 1> dataBytes{78};

        CanFrame frame{};
        frame.flags = {};
        frame.canId = 0x12;
        frame.dlc = 1;
        frame.sdt = 0;
        frame.vcid = 0;
        frame.af = 0;
        frame.dataField = SilKit::Util::MakeSpan(dataBytes);

        // Every other frame is sent as one-shot (a single transmit attempt)
        SilKit::Experimental::Services::Can::CanTransmitOptions oneShot{};
        oneShot.maxTransmitAttempts = 1;

        if (now < _sendUntilMs)
        {
            for (size_t i = 0; i < _numFramesPerSimStep; ++i)
            {
                if (i % 2 == 0)
                {
                    controller->SendFrame(frame);
                }
                else
                {
                    SilKit::Experimental::Services::Can::SendFrame(controller, frame, oneShot);
                }
                sendCount++;
            }
        }
    }

    void SetupCanController(Orchestration::ILifecycleService* lifecycleService, ICanController* controller,
                            CallCountsSilKitHandlersCan& callCountsSilKitHandlersCan)
    {
        controller->AddFrameHandler([&callCountsSilKitHandlersCan](ICanController*, const CanFrameEvent& /*msg*/) {
            callCountsSilKitHandlersCan.FrameHandler++;
        });
        const bool isSimulated = &callCountsSilKitHandlersCan == &callCounts.silKitHandlersCanSimulated;
        SilKit::Experimental::Services::Can::AddFrameWithChecksumsHandler(
            controller,
            [&callCountsSilKitHandlersCan, isSimulated](
                ICanController*, const SilKit::Experimental::Services::Can::CanFrameEventWithChecksums& msg) {
            // The network simulator in this test sets the CRC to the CAN ID; without one, no checksum is valid
            using SilKit::Experimental::Services::Can::CanChecksumField;
            EXPECT_EQ(msg.checksums.IsValid(CanChecksumField::Crc), isSimulated);
            EXPECT_FALSE(msg.checksums.IsValid(CanChecksumField::Pcrc));
            EXPECT_EQ(msg.checksums.crc, isSimulated ? msg.frameEvent.frame.canId : 0u);
            callCountsSilKitHandlersCan.FrameWithChecksumsHandler++;
        });
        controller->AddFrameTransmitHandler(
            [&callCountsSilKitHandlersCan](ICanController*, const CanFrameTransmitEvent& /*msg*/) {
            callCountsSilKitHandlersCan.FrameTransmitHandler++;
        });
        controller->AddStateChangeHandler(
            [&callCountsSilKitHandlersCan](ICanController*, const CanStateChangeEvent& /*msg*/) {
            callCountsSilKitHandlersCan.StateChangeHandler++;
        });
        controller->AddErrorStateChangeHandler(
            [&callCountsSilKitHandlersCan](ICanController*, const CanErrorStateChangeEvent& /*msg*/) {
            callCountsSilKitHandlersCan.ErrorStateChangeHandler++;
        });
        SilKit::Experimental::Services::Can::AddErrorFrameHandler(
            controller, [&callCountsSilKitHandlersCan](
                            ICanController*, const SilKit::Experimental::Services::Can::CanErrorFrameEvent& msg) {
            EXPECT_EQ(msg.errorType, SilKit::Experimental::Services::Can::CanErrorType::AckError);
            EXPECT_EQ(msg.errorBitPosition, 33u);
            EXPECT_EQ(msg.errorSide, SilKit::Experimental::Services::Can::CanErrorSide::Tx);
            EXPECT_EQ(msg.affectedFrame.canId, 0x12u);
            EXPECT_EQ(msg.affectedFrame.dlc, 1u);
            EXPECT_EQ(std::vector<uint8_t>(msg.affectedFrame.dataField.begin(), msg.affectedFrame.dataField.end()),
                      std::vector<uint8_t>{78});
            callCountsSilKitHandlersCan.ErrorFrameHandler++;
        });
        SilKit::Experimental::Services::Can::AddErrorCountersChangeHandler(
            controller,
            [&callCountsSilKitHandlersCan](
                ICanController*, const SilKit::Experimental::Services::Can::CanErrorCountersChangeEvent& msg) {
            EXPECT_EQ(msg.transmitErrorCount, 256u);
            EXPECT_EQ(msg.receiveErrorCount, 0u);
            EXPECT_EQ(msg.lastTransmitErrorCount, 248u);
            EXPECT_EQ(msg.lastReceiveErrorCount, 0u);
            callCountsSilKitHandlersCan.ErrorCountersChangeHandler++;
        });
        SilKit::Experimental::Services::Can::AddErrorFrameTransmitHandler(
            controller,
            [&callCountsSilKitHandlersCan](ICanController*,
                                           const SilKit::Experimental::Services::Can::CanErrorFrameTransmitEvent& msg) {
            EXPECT_EQ(msg.status, CanTransmitStatus::Transmitted);
            EXPECT_EQ(msg.userContext, reinterpret_cast<void*>(0x2076));
            callCountsSilKitHandlersCan.ErrorFrameTransmitHandler++;
        });

        lifecycleService->SetCommunicationReadyHandler([controller] {
            controller->SetBaudRate(10'000, 1'000'000, 2'000'000);
            SilKit::Experimental::Services::Can::CanTransmitQueueConfiguration queueConfiguration{};
            queueConfiguration.mode = SilKit::Experimental::Services::Can::CanTransmitQueueMode::Fifo;
            queueConfiguration.limit = 5;
            SilKit::Experimental::Services::Can::SetTransmitQueueConfiguration(controller, queueConfiguration);
            // Has no effect without a network simulator
            SilKit::Experimental::Services::Can::CanErrorFrameRequest errorFrame{};
            errorFrame.errorType = SilKit::Experimental::Services::Can::CanErrorType::FormError;
            errorFrame.errorSide = SilKit::Experimental::Services::Can::CanErrorSide::Rx;
            errorFrame.errorBitPosition = 12;
            SilKit::Experimental::Services::Can::SendErrorFrame(controller, errorFrame,
                                                                reinterpret_cast<void*>(0x2076));
            controller->Start();
        });
    }
};

class MySimulatedCanController
    : public MySimulatedController
    , public ISimulatedCanController
{
public:
    MySimulatedCanController(MySimulatedNetwork* mySimulatedNetwork, ControllerDescriptor controllerDescriptor)
        : MySimulatedController(mySimulatedNetwork, controllerDescriptor)
    {
    }

    void OnSetControllerMode(const CanControllerMode& controllerMode) override;
    void OnSetBaudrate(const CanConfigureBaudrate& configureBaudrate) override;
    void OnFrameRequest(const CanFrameRequest& frameRequest) override;
    void OnSetTransmitQueueConfiguration(
        const SilKit::Experimental::Services::Can::CanTransmitQueueConfiguration& configuration) override;
    void OnErrorFrameRequest(const CanErrorFrameRequest& errorFrameRequest) override;
};


auto MySimulatedNetwork::ProvideSimulatedController(ControllerDescriptor controllerDescriptor) -> ISimulatedController*
{
    callCounts.simulatedNetwork.ProvideSimulatedController++;
    _controllerDescriptors.push_back(controllerDescriptor);

    switch (_networkType)
    {
    case SimulatedNetworkType::CAN:
    {
        _mySimulatedControllers.emplace_back(std::make_unique<MySimulatedCanController>(this, controllerDescriptor));
        return _mySimulatedControllers.back().get();
    }
    default:
        break;
    }

    return {};
}

// ISimulatedCanController

void MySimulatedCanController::OnSetControllerMode(const CanControllerMode& /*controllerMode*/)
{
    callCounts.netSimCan.OnSetControllerMode++;

    std::array<ControllerDescriptor, 1> receiverArray{_controllerDescriptor};
    auto receiver = SilKit::Util::MakeSpan(receiverArray);

    CanStateChangeEvent stateChangeEvent{};
    stateChangeEvent.state = CanControllerState::Started;
    _mySimulatedNetwork->GetCanEventProducer()->Produce(std::move(stateChangeEvent), receiver);

    CanErrorStateChangeEvent errorStateChangeEvent{};
    errorStateChangeEvent.errorState = CanErrorState::BusOff;
    _mySimulatedNetwork->GetCanEventProducer()->Produce(std::move(errorStateChangeEvent), receiver);

    SilKit::Experimental::Services::Can::CanErrorFrameEvent errorFrameEvent{};
    errorFrameEvent.errorType = SilKit::Experimental::Services::Can::CanErrorType::AckError;
    errorFrameEvent.direction = TransmitDirection::TX;
    errorFrameEvent.errorBitPosition = 33;
    errorFrameEvent.errorBitsDominant = 6;
    errorFrameEvent.errorBitsRecessive = 8;
    errorFrameEvent.errorSide = SilKit::Experimental::Services::Can::CanErrorSide::Tx;
    std::array<uint8_t, 1> affectedData{78};
    errorFrameEvent.affectedFrame.canId = 0x12;
    errorFrameEvent.affectedFrame.dlc = 1;
    errorFrameEvent.affectedFrame.dataField = SilKit::Util::MakeSpan(affectedData);
    _mySimulatedNetwork->GetCanEventProducer()->Produce(errorFrameEvent, receiver);

    SilKit::Experimental::Services::Can::CanErrorCountersChangeEvent errorCountersChangeEvent{};
    errorCountersChangeEvent.transmitErrorCount = 256;
    errorCountersChangeEvent.receiveErrorCount = 0;
    errorCountersChangeEvent.lastTransmitErrorCount = 248;
    errorCountersChangeEvent.lastReceiveErrorCount = 0;
    _mySimulatedNetwork->GetCanEventProducer()->Produce(errorCountersChangeEvent, receiver);
}

void MySimulatedCanController::OnSetTransmitQueueConfiguration(
    const SilKit::Experimental::Services::Can::CanTransmitQueueConfiguration& configuration)
{
    EXPECT_EQ(configuration.mode, SilKit::Experimental::Services::Can::CanTransmitQueueMode::Fifo);
    EXPECT_EQ(configuration.limit, 5u);
    callCounts.netSimCan.OnSetTransmitQueueConfiguration++;
}

void MySimulatedCanController::OnErrorFrameRequest(const CanErrorFrameRequest& errorFrameRequest)
{
    EXPECT_EQ(errorFrameRequest.errorFrame.errorType, SilKit::Experimental::Services::Can::CanErrorType::FormError);
    EXPECT_EQ(errorFrameRequest.errorFrame.errorSide, SilKit::Experimental::Services::Can::CanErrorSide::Rx);
    EXPECT_EQ(errorFrameRequest.errorFrame.errorBitPosition, 12u);
    callCounts.netSimCan.OnErrorFrameRequest++;

    // Report the result to the requesting controller
    SilKit::Experimental::Services::Can::CanErrorFrameTransmitEvent transmitEvent{};
    transmitEvent.status = CanTransmitStatus::Transmitted;
    transmitEvent.userContext = errorFrameRequest.userContext;

    std::array<ControllerDescriptor, 1> receiverArray{_controllerDescriptor};
    _mySimulatedNetwork->GetCanEventProducer()->Produce(transmitEvent, SilKit::Util::MakeSpan(receiverArray));
}

void MySimulatedCanController::OnSetBaudrate(const CanConfigureBaudrate& /*configureBaudrate*/)
{
    callCounts.netSimCan.OnSetBaudrate++;
}

void MySimulatedCanController::OnFrameRequest(const CanFrameRequest& frameRequest)
{
    callCounts.netSimCan.OnFrameRequest++;
    if (frameRequest.transmitOptions.maxTransmitAttempts == 1)
    {
        callCounts.netSimCan.OnFrameRequestOneShot++;
    }

    // Send acknowledge back to the sending controller
    CanFrameTransmitEvent ack;
    ack.canId = frameRequest.frame.canId;
    ack.status = CanTransmitStatus::Transmitted;
    ack.userContext = frameRequest.userContext;

    std::array<ControllerDescriptor, 1> receiverArray{_controllerDescriptor};
    auto receiver = SilKit::Util::MakeSpan(receiverArray);
    _mySimulatedNetwork->GetCanEventProducer()->Produce(std::move(ack), receiver);

    // Distribute the frame to all controllers in the network
    CanFrameEvent frameEvent;
    frameEvent.timestamp = std::chrono::nanoseconds{0};
    frameEvent.direction = TransmitDirection::RX;
    frameEvent.frame = frameRequest.frame;
    frameEvent.userContext = frameRequest.userContext;
    std::vector<uint8_t> payloadBytes{frameRequest.frame.dataField.begin(), frameRequest.frame.dataField.end()};

    frameEvent.frame.dataField = SilKit::Util::ToSpan(payloadBytes);
    SilKit::Experimental::Services::Can::CanFrameEventWithChecksums frameEventWithChecksums{frameEvent, {}};
    frameEventWithChecksums.checksums.crc = frameEvent.frame.canId;
    frameEventWithChecksums.checksums.validFields =
        static_cast<uint8_t>(SilKit::Experimental::Services::Can::CanChecksumField::Crc);
    _mySimulatedNetwork->GetCanEventProducer()->Produce(frameEventWithChecksums,
                                                        _mySimulatedNetwork->GetAllControllerDescriptors());
}

// Testing NetSim API with CAN
// Covers:
// - Trivial and simulated CanControllers in one simulation
// - Correct routing of simulated CAN messages
// - Network Simulator participant has CanControllers itself

TEST_F(ITest_NetSimCan, basic_networksimulation_can)
{
    {
        // ----------------------------
        // NetworkSimulator
        // ----------------------------

        //auto configWithLogging = MakeParticipantConfigurationStringWithLogging(SilKit::Services::Logging::Level::Info);
        auto&& simParticipant = _simTestHarness->GetParticipant(_participantNameNetSim);
        auto&& lifecycleService = simParticipant->GetOrCreateLifecycleService();
        auto&& timeSyncService = simParticipant->GetOrCreateTimeSyncService();
        auto&& networkSimulator = simParticipant->GetOrCreateNetworkSimulator();

        auto simulatedNetwork = std::make_unique<MySimulatedNetwork>(SimulatedNetworkType::CAN, _simulatedNetworkName);
        networkSimulator->SimulateNetwork(_simulatedNetworkName, SimulatedNetworkType::CAN,
                                          std::move(simulatedNetwork));

        for (const auto& emptyNetworkName : _emptyNetworks)
        {
            auto emptyCanNetwork =
                std::make_unique<MySimulatedNetwork>(SimulatedNetworkType::FlexRay, emptyNetworkName);
            networkSimulator->SimulateNetwork(emptyNetworkName, SimulatedNetworkType::FlexRay,
                                              std::move(emptyCanNetwork));
        }

        // The network simulator has a simulated controller as well
        auto&& participant = simParticipant->Participant();
        auto&& canController = participant->CreateCanController("CAN1", _simulatedNetworkName);
        SetupCanController(lifecycleService, canController, callCounts.silKitHandlersCanSimulated);

        networkSimulator->Start();

        timeSyncService->SetSimulationStepHandler(
            [this, lifecycleService, canController](auto now, const std::chrono::nanoseconds /*duration*/) {
            if (now == _stopAtMs)
            {
                lifecycleService->Stop("stopping the simulation");
            }
            else
            {
                SendCanFrames(now, canController, callCounts.silKitSentMsgCan.SentFramesSimulated);
            }
        }, _stepSize);
    }

    {
        // ----------------------------
        // Simulated Participants
        // ----------------------------

        for (const auto& participantName : _participantNamesSimulated)
        {
            auto&& simParticipant = _simTestHarness->GetParticipant(participantName);
            auto&& lifecycleService = simParticipant->GetOrCreateLifecycleService();
            auto&& timeSyncService = simParticipant->GetOrCreateTimeSyncService();

            auto&& participant = simParticipant->Participant();
            auto&& canController = participant->CreateCanController("CAN1", _simulatedNetworkName);
            SetupCanController(lifecycleService, canController, callCounts.silKitHandlersCanSimulated);

            timeSyncService->SetSimulationStepHandler(
                [this, canController](auto now, const std::chrono::nanoseconds /*duration*/) {
                SendCanFrames(now, canController, callCounts.silKitSentMsgCan.SentFramesSimulated);
            }, _stepSize);
        }
    }

    {
        // ----------------------------
        // Trivial Participants
        // ----------------------------

        for (const auto& participantName : _participantNamesTrivial)
        {
            auto&& simParticipant = _simTestHarness->GetParticipant(participantName);
            auto&& lifecycleService = simParticipant->GetOrCreateLifecycleService();
            auto&& timeSyncService = simParticipant->GetOrCreateTimeSyncService();

            auto&& participant = simParticipant->Participant();
            auto&& canController = participant->CreateCanController("CAN1", _trivialNetworkName);
            SetupCanController(lifecycleService, canController, callCounts.silKitHandlersCanTrivial);

            timeSyncService->SetSimulationStepHandler(
                [this, canController](auto now, const std::chrono::nanoseconds /*duration*/) {
                SendCanFrames(now, canController, callCounts.silKitSentMsgCan.SentFramesTrivial);
            }, _stepSize);
        }
    }

    auto ok = _simTestHarness->Run(5s);
    ASSERT_TRUE(ok) << "SimTestHarness should terminate without timeout";

    const size_t numSimulatedCanControllers =
        _numParticipantsSimulated + 1; // +1 for the CAN controller on the Netsim participant
    const size_t numSentFramesSimulated = numSimulatedCanControllers * _numFramesPerSimStep * _numSimSteps;
    const size_t numSentFramesTrivial = _numParticipantsTrivial * _numFramesPerSimStep * _numSimSteps;

    EXPECT_EQ(callCounts.simulatedNetwork.EventProducer, _numSimulatedNetworks);
    EXPECT_EQ(callCounts.simulatedNetwork.ProvideSimulatedController, numSimulatedCanControllers);

    EXPECT_EQ(callCounts.silKitHandlersCanSimulated.FrameHandler, numSentFramesSimulated * numSimulatedCanControllers);
    EXPECT_EQ(callCounts.silKitHandlersCanTrivial.FrameHandler,
              numSentFramesTrivial * (_numParticipantsTrivial - 1)); // FrameHandler filters messages from sender
    EXPECT_EQ(callCounts.silKitHandlersCanSimulated.FrameTransmitHandler, numSentFramesSimulated);
    EXPECT_EQ(callCounts.silKitHandlersCanTrivial.FrameTransmitHandler, numSentFramesTrivial);
    EXPECT_EQ(callCounts.silKitHandlersCanSimulated.StateChangeHandler, numSimulatedCanControllers);
    EXPECT_EQ(callCounts.silKitHandlersCanTrivial.StateChangeHandler, _numParticipantsTrivial);
    EXPECT_EQ(callCounts.silKitHandlersCanSimulated.ErrorStateChangeHandler, numSimulatedCanControllers);
    EXPECT_EQ(callCounts.silKitHandlersCanTrivial.ErrorStateChangeHandler, 0u);
    EXPECT_EQ(callCounts.silKitHandlersCanSimulated.ErrorFrameHandler, numSimulatedCanControllers);
    EXPECT_EQ(callCounts.silKitHandlersCanTrivial.ErrorFrameHandler, 0u);
    EXPECT_EQ(callCounts.silKitHandlersCanSimulated.ErrorCountersChangeHandler, numSimulatedCanControllers);
    EXPECT_EQ(callCounts.silKitHandlersCanTrivial.ErrorCountersChangeHandler, 0u);
    EXPECT_EQ(callCounts.silKitHandlersCanSimulated.ErrorFrameTransmitHandler, numSimulatedCanControllers);
    EXPECT_EQ(callCounts.silKitHandlersCanTrivial.ErrorFrameTransmitHandler, 0u);
    EXPECT_EQ(callCounts.netSimCan.OnErrorFrameRequest, numSimulatedCanControllers);
    EXPECT_EQ(callCounts.silKitHandlersCanSimulated.FrameWithChecksumsHandler,
              callCounts.silKitHandlersCanSimulated.FrameHandler.load());
    EXPECT_EQ(callCounts.silKitHandlersCanTrivial.FrameWithChecksumsHandler,
              callCounts.silKitHandlersCanTrivial.FrameHandler.load());

    EXPECT_EQ(callCounts.netSimCan.OnFrameRequest, numSentFramesSimulated);
    EXPECT_EQ(callCounts.netSimCan.OnSetBaudrate, numSimulatedCanControllers);
    EXPECT_EQ(callCounts.netSimCan.OnSetControllerMode, numSimulatedCanControllers);
    EXPECT_EQ(callCounts.netSimCan.OnSetTransmitQueueConfiguration, numSimulatedCanControllers);
    EXPECT_EQ(callCounts.netSimCan.OnFrameRequestOneShot,
              numSimulatedCanControllers * (_numFramesPerSimStep / 2) * _numSimSteps);

    EXPECT_EQ(callCounts.silKitSentMsgCan.SentFramesSimulated, numSentFramesSimulated);
    EXPECT_EQ(callCounts.silKitSentMsgCan.SentFramesTrivial, numSentFramesTrivial);
}

} //end namespace
