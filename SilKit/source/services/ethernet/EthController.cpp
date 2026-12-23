// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "services/ethernet/EthController.hpp"
#include "silkit/services/logging/ILogger.hpp"

#include "core/internal/CopyPayload.hpp"
#include "core/service/IServiceDiscovery.hpp"
#include "core/service/ServiceDatatypes.hpp"
#include "tracing/Tracing.hpp"
#include "services/logging/LoggerMessage.hpp"

namespace SilKit {
namespace Services {
namespace Ethernet {

EthController::EthController(Core::IParticipantInternal* participant, Config::EthernetController config,
                             Services::Orchestration::ITimeProvider* timeProvider)
    : _participant(participant)
    , _config{std::move(config)}
    , _simulationBehavior{participant, this, timeProvider}
    , _timeProvider{timeProvider}
    , _replayActive{Tracing::IsValidReplayConfig(_config.replay)}
    , _logger{participant->GetLoggerInternal()}
{
}

//------------------------
// Trivial or detailed
//------------------------

void EthController::RegisterServiceDiscovery()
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

void EthController::SetDetailedBehavior(const Core::ServiceDescriptor& remoteServiceDescriptor)
{
    _simulationBehavior.SetDetailedBehavior(remoteServiceDescriptor);
}

void EthController::SetTrivialBehavior()
{
    _simulationBehavior.SetTrivialBehavior();
}

EthernetState EthController::GetState()
{
    return _ethState;
}

auto EthController::IsRelevantNetwork(const Core::ServiceDescriptor& remoteServiceDescriptor) const -> bool
{
    // NetSim uses ServiceType::Link and the simulated networkName
    return remoteServiceDescriptor.GetServiceType() == SilKit::Core::ServiceType::Link
           && remoteServiceDescriptor.GetNetworkName() == _serviceDescriptor.GetNetworkName();
}

auto EthController::AllowReception(const IServiceEndpoint* from) const -> bool
{
    return _simulationBehavior.AllowReception(from);
}

template <typename MsgT>
void EthController::SendMsg(MsgT&& msg)
{
    _simulationBehavior.SendMsg(std::move(msg));
}

//------------------------
// Public API + Helpers
//------------------------

void EthController::Activate()
{
    // Check if the Controller has already been activated
    if (_ethState != EthernetState::Inactive)
        return;

    EthernetSetMode msg{EthernetMode::Active};
    SendMsg(msg);
}

void EthController::Deactivate()
{
    // Check if the Controller has already been deactivated
    if (_ethState == EthernetState::Inactive)
        return;

    EthernetSetMode msg{EthernetMode::Inactive};
    SendMsg(msg);
}

void EthController::SendFrame(EthernetFrame frame, void* userContext)
{
    if (Tracing::IsReplayEnabledFor(_config.replay, Config::Replay::Direction::Send))
    {
        if (!_logOnce.WasCalled())
        { 
            _logger->MakeMessage(Logging::Level::Debug, TopicOf(*this))
                .SetMessage("EthController: Ignoring SendFrame API call due to Replay config on {}", _config.name)
                .Dispatch();
        }
        return;
    }
    return SendFrameInternal(frame, userContext);
}
void EthController::SendFrameInternal(EthernetFrame frame, void* userContext)
{
    WireEthernetFrameEvent msg{};
    if (frame.raw.size() >= Core::OutOfLinePayloadThreshold)
    {
        msg.frame.raw = VSilKit::CopyPayload(_participant->GetPayloadAllocator(), frame.raw);
    }
    else
    {
        // NB: also pads short frames
        msg.frame = MakeWireEthernetFrame(frame);
    }
    msg.userContext = userContext;
    msg.timestamp = _timeProvider->Now();

    _tracer.Trace(Services::TransmitDirection::TX, msg.timestamp, frame);
    SendMsg(std::move(msg));
}

//------------------------
// ReceiveMsg
//------------------------

void EthController::ReceiveMsg(const IServiceEndpoint* from, const WireEthernetFrameEvent& msg)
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
                .SetMessage("EthController: Ignoring ReceiveMsg API call due to Replay config on {}", _config.name)
                .Dispatch();
        }
        return;
    }
    return ReceiveMsgInternal(from, msg);
}

void EthController::ReceiveMsgInternal(const IServiceEndpoint* from, const WireEthernetFrameEvent& msg)
{
    // The event instance that is passed to the handlers
    auto ethernetFrameEvent = ToEthernetFrameEvent(msg);

    // If padding is required, this vector will hold the storage of the padded data. The vector must be alive until
    // _after_ CallHandlers has finished.
    std::vector<uint8_t> newData;

    constexpr static const size_t minimumEthernetFrameSizeWithoutFcs = 60;
    if (msg.frame.raw.AsSpan().size() < minimumEthernetFrameSizeWithoutFcs)
    {
        // This span holds the received raw frame data, it is used as the source
        auto rawSpan = msg.frame.raw.AsSpan();

        // reserve enough storage, this avoids multiple allocations during the copy and padding
        newData.reserve(minimumEthernetFrameSizeWithoutFcs);

        // copy the short frame data and pad with zeros
        std::copy(rawSpan.begin(), rawSpan.end(), std::back_inserter(newData));
        newData.resize(minimumEthernetFrameSizeWithoutFcs);

        // replace the raw frame data with a span of the bytes in newData
        ethernetFrameEvent.frame.raw = SilKit::Util::Span<const uint8_t>{newData};
    }

    const auto frameDirection = static_cast<DirectionMask>(ethernetFrameEvent.direction);
    constexpr auto txDirection = static_cast<DirectionMask>(TransmitDirection::TX);
    if ((frameDirection & txDirection) != txDirection)
    {
        ethernetFrameEvent.userContext = nullptr;
    }

    // Only use ethernetFrameEvent, not msg, as it may contain the unpadded frame
    if (from != this)
    {
        // Loop back messags are traced in SimBehavior directly
        _tracer.Trace(ethernetFrameEvent.direction, ethernetFrameEvent.timestamp, ethernetFrameEvent.frame);
    }
    CallHandlers(ethernetFrameEvent);
}

void EthController::ReceiveMsg(const IServiceEndpoint* from, const EthernetFrameTransmitEvent& msg)
{
    if (!AllowReception(from))
    {
        return;
    }

    _simulationBehavior.OnReceiveAck(msg);
    CallHandlers(msg);
}

void EthController::ReceiveMsg(const IServiceEndpoint* from, const EthernetStatus& msg)
{
    if (!AllowReception(from))
    {
        return;
    }

    // In case we are in early startup, ensure we tell our participants the bit rate first
    // and the state later.
    if (msg.bitrate != _ethBitRate)
    {
        _ethBitRate = msg.bitrate;
        CallHandlers(EthernetBitrateChangeEvent{msg.timestamp, msg.bitrate});
    }

    if (msg.state != _ethState)
    {
        _ethState = msg.state;
        CallHandlers(EthernetStateChangeEvent{msg.timestamp, msg.state});
    }
}

// IReplayDataProvider

void EthController::ReplayMessage(const IReplayMessage* message)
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
    case SilKit::Services::TransmitDirection::TXRX:
        if (IsReplayEnabledFor(_config.replay, Config::Replay::Direction::Receive))
        {
            ReplayReceive(message);
        }
        if (IsReplayEnabledFor(_config.replay, Config::Replay::Direction::Send))
        {
            ReplaySend(message);
        }
        break;
    case SilKit::Services::TransmitDirection::Undefined:
    default:
        throw SilKitError("EthController: replay message has undefined Direction");
        break;
    }
}

//------------------------
// Handlers
//------------------------

HandlerId EthController::AddFrameHandler(FrameHandler handler, DirectionMask directionMask)
{
    return AddHandler(FrameHandler{[handler = std::move(handler), directionMask](
                                       IEthernetController* controller, const EthernetFrameEvent& ethernetFrameEvent) {
        if (static_cast<DirectionMask>(ethernetFrameEvent.direction) & directionMask)
        {
            handler(controller, ethernetFrameEvent);
        }
    }});
}

void EthController::RemoveFrameHandler(HandlerId handlerId)
{
    if (!RemoveHandler<EthernetFrameEvent>(handlerId))
    {
        _participant->GetLoggerInternal()->MakeMessage(Logging::Level::Warn, TopicOf(*this))
            .SetMessage("RemoveFrameHandler failed: Unknown HandlerId.")
            .Dispatch();
    }
}

HandlerId EthController::AddFrameTransmitHandler(FrameTransmitHandler handler,
                                                 EthernetTransmitStatusMask transmitStatusMask)
{
    return AddHandler(FrameTransmitHandler{
        [handler = std::move(handler), transmitStatusMask](
            IEthernetController* controller, const EthernetFrameTransmitEvent& ethernetFrameTransmitEvent) {
        if (static_cast<EthernetTransmitStatusMask>(ethernetFrameTransmitEvent.status) & transmitStatusMask)
        {
            handler(controller, ethernetFrameTransmitEvent);
        }
    }});
}

void EthController::RemoveFrameTransmitHandler(HandlerId handlerId)
{
    if (!RemoveHandler<EthernetFrameTransmitEvent>(handlerId))
    {
        _participant->GetLoggerInternal()->MakeMessage(Logging::Level::Warn, TopicOf(*this))
            .SetMessage("RemoveFrameTransmitHandler failed: Unknown HandlerId.")
            .Dispatch();
    }
}

HandlerId EthController::AddStateChangeHandler(StateChangeHandler handler)
{
    return AddHandler(std::move(handler));
}

void EthController::RemoveStateChangeHandler(HandlerId handlerId)
{
    if (!RemoveHandler<EthernetStateChangeEvent>(handlerId))
    {
        _participant->GetLoggerInternal()->MakeMessage(Logging::Level::Warn, TopicOf(*this))
            .SetMessage("RemoveStateChangeHandler failed: Unknown HandlerId.")
            .Dispatch();
    }
}

HandlerId EthController::AddBitrateChangeHandler(BitrateChangeHandler handler)
{
    return AddHandler(std::move(handler));
}

void EthController::RemoveBitrateChangeHandler(HandlerId handlerId)
{
    if (!RemoveHandler<EthernetBitrateChangeEvent>(handlerId))
    {
        _participant->GetLoggerInternal()->MakeMessage(Logging::Level::Warn, TopicOf(*this))
            .SetMessage("RemoveBitrateChangeHandler failed: Unknown HandlerId.")
            .Dispatch();
    }
}

template <typename MsgT>
HandlerId EthController::AddHandler(CallbackT<MsgT> handler)
{
    auto& callbacks = std::get<CallbacksT<MsgT>>(_callbacks);
    return callbacks.Add(std::move(handler));
}

template <typename MsgT>
auto EthController::RemoveHandler(HandlerId handlerId) -> bool
{
    auto& callbacks = std::get<CallbacksT<MsgT>>(_callbacks);
    return callbacks.Remove(handlerId);
}

template <typename MsgT>
void EthController::CallHandlers(const MsgT& msg)
{
    auto& callbacks = std::get<CallbacksT<MsgT>>(_callbacks);
    callbacks.InvokeAll(this, msg);
}

void EthController::ReplaySend(const IReplayMessage* replayMessage)
{
    // need to copy the message here.
    // will throw if invalid message type.
    Services::Ethernet::WireEthernetFrame frame =
        dynamic_cast<const Services::Ethernet::WireEthernetFrame&>(*replayMessage);

    EthernetFrame msg{};
    msg.raw = frame.raw.AsSpan();

    SendFrameInternal(msg, nullptr);
}

void EthController::ReplayReceive(const IReplayMessage* replayMessage)
{
    static Tracing::ReplayServiceDescriptor replayService;
    Services::Ethernet::WireEthernetFrame frame =
        dynamic_cast<const Services::Ethernet::WireEthernetFrame&>(*replayMessage);
    Services::Ethernet::WireEthernetFrameEvent msg{};
    msg.timestamp = replayMessage->Timestamp();
    msg.frame = std::move(frame);
    msg.direction = TransmitDirection::RX;
    msg.userContext = nullptr;
    ReceiveMsgInternal(&replayService, msg);
}

} // namespace Ethernet
} // namespace Services
} // namespace SilKit
