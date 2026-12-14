// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "services/can/CanController.hpp"
#include "services/can/SimBehaviorTrivial.hpp"
#include "util/Assert.hpp"

#include "services/logging/ILoggerInternal.hpp"


namespace SilKit {
namespace Services {
namespace Can {

SimBehaviorTrivial::SimBehaviorTrivial(Core::IParticipantInternal* participant, CanController* canController,
                                       Services::Orchestration::ITimeProvider* timeProvider)
    : _participant{participant}
    , _parentController{canController}
    , _parentServiceEndpoint{dynamic_cast<Core::IServiceEndpoint*>(canController)}
    , _timeProvider{timeProvider}
{
    (void)_parentController;
}

template <typename MsgT>
void SimBehaviorTrivial::ReceiveMsg(const MsgT& msg)
{
    auto receivingController = dynamic_cast<Core::IMessageReceiver<MsgT>*>(_parentController);
    SILKIT_ASSERT(receivingController);
    receivingController->ReceiveMsg(_parentServiceEndpoint, msg);
}

auto SimBehaviorTrivial::AllowReception(const Core::IServiceEndpoint* /*from*/) const -> bool
{
    return true;
}

void SimBehaviorTrivial::SendMsg(CanConfigureBaudrate&& /*baudRate*/) {}

void SimBehaviorTrivial::SendMsg(CanConfigureTransmitQueue&& /*transmitQueueConfiguration*/)
{
    // The transmit queue is only modeled by a network simulator
    _participant->GetLoggerInternal()
        ->MakeMessage(SilKit::Services::Logging::Level::Debug, TopicOf(*this))
        .SetMessage("The transmit queue configuration has no effect without a network simulator.")
        .Dispatch();
}

void SimBehaviorTrivial::SendMsg(WireCanErrorFrameRequest&& errorFrameRequest)
{
    if (_parentController->GetState() != CanControllerState::Started)
    {
        _participant->GetLoggerInternal()
            ->MakeMessage(SilKit::Services::Logging::Level::Warn, TopicOf(*this))
            .SetMessage("SendErrorFrame is called although can controller is not in state CanController::Started.")
            .Dispatch();
        return;
    }

    const auto now = _timeProvider->Now();

    // There is no bus and no frame the error could belong to: the error frame is delivered as requested
    WireCanErrorFrameEvent errorFrameEvent{};
    errorFrameEvent.timestamp = now;
    errorFrameEvent.errorType = errorFrameRequest.errorFrame.errorType;
    errorFrameEvent.errorBitPosition = errorFrameRequest.errorFrame.errorBitPosition;
    errorFrameEvent.errorBitsDominant = errorFrameRequest.errorFrame.errorBitsDominant;
    errorFrameEvent.errorBitsRecessive = errorFrameRequest.errorFrame.errorBitsRecessive;
    errorFrameEvent.errorSide = errorFrameRequest.errorFrame.errorSide;

    // Send to others as RX
    errorFrameEvent.direction = TransmitDirection::RX;
    _participant->SendMsg(_parentServiceEndpoint, errorFrameEvent);

    // Self delivery as TX
    errorFrameEvent.direction = TransmitDirection::TX;
    ReceiveMsg(errorFrameEvent);

    // Self acknowledge
    WireCanErrorFrameTransmitEvent ack{};
    ack.timestamp = now;
    ack.status = CanTransmitStatus::Transmitted;
    ack.userContext = errorFrameRequest.userContext;
    ReceiveMsg(ack);
}

void SimBehaviorTrivial::SendMsg(CanSetControllerMode&& mode)
{
    CanControllerStatus newStatus{};
    newStatus.timestamp = _timeProvider->Now();
    newStatus.controllerState = mode.mode;

    ReceiveMsg(newStatus);
}

void SimBehaviorTrivial::SendMsg(WireCanFrameEvent&& canFrameEvent)
{
    if (_parentController->GetState() == CanControllerState::Started)
    {
        auto now = _timeProvider->Now();
        // The event is ours (rvalue): reuse it instead of copying it, which would also copy the data field's reference
        canFrameEvent.timestamp = now;

        // Send to others as RX
        canFrameEvent.direction = TransmitDirection::RX;
        _participant->SendMsg(_parentServiceEndpoint, canFrameEvent);

        // Self delivery as TX (handles TX tracing)
        canFrameEvent.direction = TransmitDirection::TX;
        ReceiveMsg(canFrameEvent);

        // Self acknowledge
        CanFrameTransmitEvent ack{};
        ack.canId = canFrameEvent.frame.canId;
        ack.status = CanTransmitStatus::Transmitted;
        ack.userContext = canFrameEvent.userContext;
        ack.timestamp = now;

        ReceiveMsg(ack);
    }
    else
    {
        _participant->GetLoggerInternal()->MakeMessage(SilKit::Services::Logging::Level::Warn, TopicOf(*this))
            .SetMessage("ICanController::SendFrame is called although can controller is not in state CanController::Started.")
            .Dispatch();
    }
}

} // namespace Can
} // namespace Services
} // namespace SilKit
