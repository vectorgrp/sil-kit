// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "silkit/services/logging/ILogger.hpp"

#include "core/service/IServiceDiscovery.hpp"
#include "core/service/ServiceDatatypes.hpp"
#include "services/can/CanController.hpp"
#include "tracing/Tracing.hpp"
#include "services/logging/LoggerMessage.hpp"

namespace SilKit {
namespace Services {
namespace Can {

CanController::CanController(Core::IParticipantInternal* participant, SilKit::Config::CanController config,
                             Services::Orchestration::ITimeProvider* timeProvider)
    : _participant(participant)
    , _config{std::move(config)}
    , _simulationBehavior{participant, this, timeProvider}
    , _replayActive{Tracing::IsValidReplayConfig(_config.replay)}
    , _logger{participant->GetLoggerInternal()}
{
}

//------------------------
// Trivial or detailed
//------------------------

void CanController::RegisterServiceDiscovery()
{
    Core::Discovery::IServiceDiscovery* disc = _participant->GetServiceDiscovery();
    disc->RegisterServiceDiscoveryHandler([this](Core::Discovery::ServiceDiscoveryEvent::Type discoveryType,
                                                 const Core::ServiceDescriptor& remoteServiceDescriptor) {
        if (_simulationBehavior.IsTrivial())
        {
            // Check if received descriptor has a matching simulated link
            if (discoveryType == Core::Discovery::ServiceDiscoveryEvent::Type::ServiceCreated
                && IsRelevantNetwork(remoteServiceDescriptor))
            {
                _logger->MakeMessage(Logging::Level::Info, TopicOf(*this))
                    .SetMessage("Controller '{}' is using the simulated network '{}' and will route all messages to "
                                "the network simulator '{}'",
                                _config.name, remoteServiceDescriptor.GetNetworkName(),
                                remoteServiceDescriptor.GetParticipantName())
                    .Dispatch();
                SetDetailedBehavior(remoteServiceDescriptor);
            }
        }
        else
        {
            if (discoveryType == Core::Discovery::ServiceDiscoveryEvent::Type::ServiceRemoved
                && IsRelevantNetwork(remoteServiceDescriptor))
            {
                _logger->MakeMessage(Logging::Level::Warn, TopicOf(*this))
                    .SetMessage("The network simulator for controller '{}' left the simulation. The controller is no "
                              "longer simulated.",
                              _config.name)
                    .Dispatch();
                SetTrivialBehavior();
            }
        }
    });
}

void CanController::SetDetailedBehavior(const Core::ServiceDescriptor& remoteServiceDescriptor)
{
    _simulationBehavior.SetDetailedBehavior(remoteServiceDescriptor);
}

void CanController::SetTrivialBehavior()
{
    _simulationBehavior.SetTrivialBehavior();
}

auto CanController::GetState() -> CanControllerState
{
    return _controllerState;
}

auto CanController::IsRelevantNetwork(const Core::ServiceDescriptor& remoteServiceDescriptor) const -> bool
{
    // NetSim uses ServiceType::Link and the simulated networkName
    return remoteServiceDescriptor.GetServiceType() == SilKit::Core::ServiceType::Link
           && remoteServiceDescriptor.GetNetworkName() == _serviceDescriptor.GetNetworkName();
}

auto CanController::AllowReception(const IServiceEndpoint* from) const -> bool
{
    return _simulationBehavior.AllowReception(from);
}

template <typename MsgT>
void CanController::SendMsg(MsgT&& msg)
{
    _simulationBehavior.SendMsg(std::move(msg));
}

//------------------------
// Public API + Helpers
//------------------------

void CanController::SetBaudRate(uint32_t rate, uint32_t fdRate, uint32_t xlRate)
{
    _baudRate.baudRate = rate;
    _baudRate.fdBaudRate = fdRate;
    _baudRate.xlBaudRate = xlRate;

    SendMsg(_baudRate);
}

void CanController::Reset()
{
    CanSetControllerMode mode;
    mode.flags.cancelTransmitRequests = 1;
    mode.flags.resetErrorHandling = 1;
    mode.mode = CanControllerState::Uninit;

    SendMsg(mode);
}

void CanController::Start()
{
    ChangeControllerMode(CanControllerState::Started);
}

void CanController::Stop()
{
    ChangeControllerMode(CanControllerState::Stopped);
}

void CanController::Sleep()
{
    ChangeControllerMode(CanControllerState::Sleep);
}

void CanController::ChangeControllerMode(CanControllerState state)
{
    CanSetControllerMode mode;
    mode.flags.cancelTransmitRequests = 0;
    mode.flags.resetErrorHandling = 0;
    mode.mode = state;

    SendMsg(mode);
}

void CanController::SendFrame(const CanFrame& frame, void* userContext)
{
    SendFrameImpl(frame, 0, userContext);
}

void CanController::SendFrame(const CanFrame& frame,
                              const SilKit::Experimental::Services::Can::CanTransmitOptions& transmitOptions,
                              void* userContext)
{
    SendFrameImpl(frame, transmitOptions.maxTransmitAttempts, userContext);
}

void CanController::SendFrameImpl(const CanFrame& frame, uint32_t maxTransmitAttempts, void* userContext)
{
    if (Tracing::IsReplayEnabledFor(_config.replay, Config::Replay::Direction::Send))
    {
        // do not allow user messages from the public API.
        // ReplaySend will send all frames.
        if (!_logOnce.WasCalled()) 
        {
            _logger->MakeMessage(Logging::Level::Debug, TopicOf(*this))
            .SetMessage("CanController: Ignoring SendFrame API call due to Replay config on {}", _config.name)
            .Dispatch();
        }
        return;
    }
    WireCanFrameEvent wireCanFrameEvent{};
    wireCanFrameEvent.frame = MakeWireCanFrame(frame);
    wireCanFrameEvent.userContext = userContext;
    wireCanFrameEvent.maxTransmitAttempts = maxTransmitAttempts;

    SendMsg(wireCanFrameEvent);
}

void CanController::SetTransmitQueueConfiguration(
    const SilKit::Experimental::Services::Can::CanTransmitQueueConfiguration& configuration)
{
    CanConfigureTransmitQueue msg{configuration};
    SendMsg(msg);
}

auto CanController::GetErrorCounters() const -> SilKit::Experimental::Services::Can::CanErrorCounters
{
    std::lock_guard<std::mutex> lock{_errorCountersMutex};
    return _errorCounters;
}

void CanController::SendErrorFrame(const SilKit::Experimental::Services::Can::CanErrorFrameRequest& errorFrame,
                                   void* userContext)
{
    WireCanErrorFrameRequest msg{errorFrame, userContext};
    SendMsg(msg);
}

//------------------------
// ReceiveMsg
//------------------------

void CanController::ReceiveMsg(const IServiceEndpoint* from, const WireCanFrameEvent& msg)
{
    if (!AllowReception(from))
    {
        return;
    }

    if (Tracing::IsReplayEnabledFor(_config.replay, Config::Replay::Direction::Receive))
    {
        if (!_logOnce.WasCalled()) 
        {
            _logger->MakeMessage(Logging::Level::Debug, TopicOf(*this))
            .SetMessage("CanController: Ignoring ReceiveMsg API call due to Replay config on {}", _config.name)
            .Dispatch(); 
        }
        return;
    }

    auto canFrameEvent = ToCanFrameEvent(msg);

    const auto frameDirection = static_cast<DirectionMask>(msg.direction);
    constexpr auto txDirection = static_cast<DirectionMask>(TransmitDirection::TX);
    if ((frameDirection & txDirection) != txDirection)
    {
        canFrameEvent.userContext = nullptr;
    }

    _tracer.Trace(msg.direction, msg.timestamp, canFrameEvent);

    CallHandlers(canFrameEvent);
    // Only build the event and lock the handlers if somebody asked for the checksums
    if (_checksumHandlerCount.load(std::memory_order_relaxed) != 0)
    {
        CallHandlers(SilKit::Experimental::Services::Can::CanFrameEventWithChecksums{canFrameEvent, msg.checksums});
    }
}

void CanController::ReceiveMsg(const IServiceEndpoint* from, const CanFrameTransmitEvent& msg)
{
    if (!AllowReception(from))
    {
        return;
    }

    CallHandlers(msg);
}

void CanController::ReceiveMsg(const IServiceEndpoint* from, const WireCanErrorFrameEvent& msg)
{
    if (!AllowReception(from))
    {
        return;
    }

    CallHandlers(ToCanErrorFrameEvent(msg));
}

void CanController::ReceiveMsg(const IServiceEndpoint* from, const WireCanErrorCountersChangeEvent& msg)
{
    if (!AllowReception(from))
    {
        return;
    }

    {
        std::lock_guard<std::mutex> lock{_errorCountersMutex};
        _errorCounters.transmitErrorCount = msg.transmitErrorCount;
        _errorCounters.receiveErrorCount = msg.receiveErrorCount;
    }

    CallHandlers(msg);
}

void CanController::ReceiveMsg(const IServiceEndpoint* from, const WireCanErrorFrameTransmitEvent& msg)
{
    if (!AllowReception(from))
    {
        return;
    }

    CallHandlers(msg);
}

void CanController::ReceiveMsg(const IServiceEndpoint* from, const CanControllerStatus& msg)
{
    if (!AllowReception(from))
    {
        return;
    }

    if (_controllerState != msg.controllerState)
    {
        _controllerState = msg.controllerState;
        CallHandlers(CanStateChangeEvent{msg.timestamp, msg.controllerState});
    }
    if (_errorState != msg.errorState)
    {
        _errorState = msg.errorState;
        CallHandlers(CanErrorStateChangeEvent{msg.timestamp, msg.errorState});
    }
}

//------------------------
// Replay
//------------------------

void CanController::ReplayMessage(const SilKit::IReplayMessage* message)
{
    if (!_replayActive)
    {
        return;
    }

    using namespace SilKit::Tracing;
    switch (message->GetDirection())
    {
    case SilKit::Services::TransmitDirection::TX:
        if (IsReplayEnabledFor(_config.replay, Config::Replay::Direction::Send))
        {
            ReplaySend(message);
        }
        break;
    case SilKit::Services::TransmitDirection::RX:
        if (IsReplayEnabledFor(_config.replay, Config::Replay::Direction::Receive))
        {
            ReplayReceive(message);
        }
        break;
    default:
        throw SilKitError("CanController: replay message has undefined Direction");
        break;
    }
}

void CanController::ReplaySend(const IReplayMessage* replayMessage)
{
    // need to copy the message here.
    // will throw if invalid message type.
    auto msgEvent = dynamic_cast<const Services::Can::WireCanFrameEvent&>(*replayMessage);
    msgEvent.userContext = nullptr;

    SendMsg(msgEvent);
}

void CanController::ReplayReceive(const IReplayMessage* replayMessage)
{
    static Tracing::ReplayServiceDescriptor replayService;
    auto frameEvent = dynamic_cast<const Services::Can::WireCanFrameEvent&>(*replayMessage);
    Services::Can::WireCanFrameEvent msg{};
    msg.timestamp = replayMessage->Timestamp();
    msg.frame = std::move(frameEvent.frame);
    msg.direction = TransmitDirection::RX;
    msg.userContext = nullptr;

    const auto msgEvent = ToCanFrameEvent(msg);
    _tracer.Trace(msg.direction, msg.timestamp, msgEvent);
    CallHandlers(msgEvent);
}

//------------------------
// Handlers
//------------------------

HandlerId CanController::AddFrameHandler(FrameHandler handler, DirectionMask directionMask)
{
    auto filter = FilterT<CanFrameEvent>{[directionMask](const CanFrameEvent& frameEvent) {
        return (((DirectionMask)frameEvent.direction & (DirectionMask)directionMask)) != 0;
    }};
    return AddHandler(std::move(handler), std::move(filter));
}

void CanController::RemoveFrameHandler(HandlerId handlerId)
{
    if (!RemoveHandler<CanFrameEvent>(handlerId))
    {
        _participant->GetLoggerInternal()->MakeMessage(Logging::Level::Warn, TopicOf(*this))
            .SetMessage("RemoveFrameHandler failed: Unknown HandlerId.")
            .Dispatch();
    }
}

HandlerId CanController::AddStateChangeHandler(StateChangeHandler handler)
{
    return AddHandler(std::move(handler));
}

void CanController::RemoveStateChangeHandler(HandlerId handlerId)
{
    if (!RemoveHandler<CanStateChangeEvent>(handlerId))
    {
        _participant->GetLoggerInternal()->MakeMessage(Logging::Level::Warn, TopicOf(*this))
            .SetMessage("RemoveStateChangeHandler failed: Unknown HandlerId.")
            .Dispatch();
    }
}

HandlerId CanController::AddErrorStateChangeHandler(ErrorStateChangeHandler handler)
{
    return AddHandler(std::move(handler));
}

void CanController::RemoveErrorStateChangeHandler(HandlerId handlerId)
{
    if (!RemoveHandler<CanErrorStateChangeEvent>(handlerId))
    {
        _participant->GetLoggerInternal()->MakeMessage(Logging::Level::Warn, TopicOf(*this))
            .SetMessage("RemoveErrorStateChangeHandler failed: Unknown HandlerId.")
            .Dispatch();
    }
}

HandlerId CanController::AddFrameTransmitHandler(FrameTransmitHandler handler, CanTransmitStatusMask statusMask)
{
    auto filter = FilterT<CanFrameTransmitEvent>{[statusMask](const CanFrameTransmitEvent& ack) {
        return ((CanTransmitStatusMask)ack.status & (CanTransmitStatusMask)statusMask) != 0;
    }};
    return AddHandler(std::move(handler), std::move(filter));
}

void CanController::RemoveFrameTransmitHandler(HandlerId handlerId)
{
    if (!RemoveHandler<CanFrameTransmitEvent>(handlerId))
    {
        _participant->GetLoggerInternal()->MakeMessage(Logging::Level::Warn, TopicOf(*this))
            .SetMessage("RemoveFrameTransmitHandler failed: Unknown HandlerId.")
            .Dispatch();
    }
}

HandlerId CanController::AddErrorFrameHandler(SilKit::Experimental::Services::Can::CanErrorFrameHandler handler)
{
    return AddHandler(std::move(handler));
}

void CanController::RemoveErrorFrameHandler(HandlerId handlerId)
{
    if (!RemoveHandler<SilKit::Experimental::Services::Can::CanErrorFrameEvent>(handlerId))
    {
        _participant->GetLoggerInternal()
            ->MakeMessage(Logging::Level::Warn, TopicOf(*this))
            .SetMessage("RemoveErrorFrameHandler failed: Unknown HandlerId.")
            .Dispatch();
    }
}

HandlerId CanController::AddErrorCountersChangeHandler(
    SilKit::Experimental::Services::Can::CanErrorCountersChangeHandler handler)
{
    return AddHandler(std::move(handler));
}

void CanController::RemoveErrorCountersChangeHandler(HandlerId handlerId)
{
    if (!RemoveHandler<SilKit::Experimental::Services::Can::CanErrorCountersChangeEvent>(handlerId))
    {
        _participant->GetLoggerInternal()
            ->MakeMessage(Logging::Level::Warn, TopicOf(*this))
            .SetMessage("RemoveErrorCountersChangeHandler failed: Unknown HandlerId.")
            .Dispatch();
    }
}

HandlerId CanController::AddFrameWithChecksumsHandler(
    SilKit::Experimental::Services::Can::CanFrameWithChecksumsHandler handler, DirectionMask directionMask)
{
    using SilKit::Experimental::Services::Can::CanFrameEventWithChecksums;
    auto filter = FilterT<CanFrameEventWithChecksums>{[directionMask](const CanFrameEventWithChecksums& event) {
        return (((DirectionMask)event.frameEvent.direction & (DirectionMask)directionMask)) != 0;
    }};
    const auto handlerId = AddHandler(std::move(handler), std::move(filter));
    _checksumHandlerCount.fetch_add(1, std::memory_order_relaxed);
    return handlerId;
}

void CanController::RemoveFrameWithChecksumsHandler(HandlerId handlerId)
{
    if (RemoveHandler<SilKit::Experimental::Services::Can::CanFrameEventWithChecksums>(handlerId))
    {
        _checksumHandlerCount.fetch_sub(1, std::memory_order_relaxed);
    }
    else
    {
        _participant->GetLoggerInternal()
            ->MakeMessage(Logging::Level::Warn, TopicOf(*this))
            .SetMessage("RemoveFrameWithChecksumsHandler failed: Unknown HandlerId.")
            .Dispatch();
    }
}

HandlerId CanController::AddErrorFrameTransmitHandler(
    SilKit::Experimental::Services::Can::CanErrorFrameTransmitHandler handler)
{
    return AddHandler(std::move(handler));
}

void CanController::RemoveErrorFrameTransmitHandler(HandlerId handlerId)
{
    if (!RemoveHandler<SilKit::Experimental::Services::Can::CanErrorFrameTransmitEvent>(handlerId))
    {
        _participant->GetLoggerInternal()
            ->MakeMessage(Logging::Level::Warn, TopicOf(*this))
            .SetMessage("RemoveErrorFrameTransmitHandler failed: Unknown HandlerId.")
            .Dispatch();
    }
}

template <typename MsgT>
HandlerId CanController::AddHandler(CallbackT<MsgT> handler, FilterT<MsgT> filter)
{
    auto& callbacks = std::get<FilteredCallbacks<MsgT>>(_callbacks);
    return callbacks.Add(std::move(handler), std::move(filter));
}

template <typename MsgT>
bool CanController::RemoveHandler(HandlerId handlerId)
{
    auto& callbacks = std::get<FilteredCallbacks<MsgT>>(_callbacks);
    return callbacks.Remove(handlerId);
}

template <typename MsgT>
void CanController::CallHandlers(const MsgT& msg)
{
    auto& callbacks = std::get<FilteredCallbacks<MsgT>>(_callbacks);
    callbacks.InvokeAll(this, msg);
}

} // namespace Can
} // namespace Services
} // namespace SilKit
