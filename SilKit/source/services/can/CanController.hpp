// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include <atomic>
#include <tuple>
#include <vector>
#include <map>
#include <mutex>

#include "silkit/services/can/ICanController.hpp"

#include "core/internal/ITimeConsumer.hpp"
#include "services/can/ICanControllerExtensions.hpp"
#include "services/can/IMsgForCanController.hpp"
#include "core/internal/IParticipantInternal.hpp"
#include "tracing/ITraceMessageSource.hpp"
#include "tracing/IReplayDataController.hpp"
#include "config/ParticipantConfiguration.hpp"

#include "services/can/SimBehavior.hpp"

#include "util/SynchronizedHandlers.hpp"

#include "services/logging/LoggerMessage.hpp"

namespace SilKit {
namespace Services {
namespace Can {

class CanController
    : public ICanController
    , public ICanControllerExtensions
    , public IMsgForCanController
    , public ITraceMessageSource
    , public Core::IServiceEndpoint
    , public Tracing::IReplayDataController
{
public:
    // ----------------------------------------
    // Public Data Types

public:
    // ----------------------------------------
    // Constructors and Destructor
    CanController() = delete;
    CanController(const CanController&) = delete;
    CanController(CanController&&) = delete;
    CanController(Core::IParticipantInternal* participant, SilKit::Config::CanController config,
                  Services::Orchestration::ITimeProvider* timeProvider);

public:
    // ----------------------------------------
    // Operator Implementations
    CanController& operator=(CanController& other) = delete;
    CanController& operator=(CanController&& other) = delete;

public:
    // ----------------------------------------
    // Public interface methods
    //
    // ICanController
    void SetBaudRate(uint32_t rate, uint32_t fdRate, uint32_t xlRate) override;

    void Reset() override;
    void Start() override;
    void Stop() override;
    void Sleep() override;

    void SendFrame(const CanFrame& msg, void* userContext = nullptr) override;

    HandlerId AddFrameHandler(FrameHandler handler,
                              DirectionMask directionMask = (DirectionMask)TransmitDirection::RX
                                                            | (DirectionMask)TransmitDirection::TX) override;
    void RemoveFrameHandler(HandlerId handlerId) override;

    HandlerId AddStateChangeHandler(StateChangeHandler handler) override;
    void RemoveStateChangeHandler(HandlerId handlerId) override;

    HandlerId AddErrorStateChangeHandler(ErrorStateChangeHandler handler) override;
    void RemoveErrorStateChangeHandler(HandlerId handlerId) override;

    HandlerId AddFrameTransmitHandler(FrameTransmitHandler handler,
                                      CanTransmitStatusMask statusMask = SilKit_CanTransmitStatus_DefaultMask) override;
    void RemoveFrameTransmitHandler(HandlerId handlerId) override;

    // ICanControllerExtensions
    auto AddErrorFrameHandler(SilKit::Experimental::Services::Can::CanErrorFrameHandler handler) -> HandlerId override;
    void RemoveErrorFrameHandler(HandlerId handlerId) override;

    auto AddErrorCountersChangeHandler(SilKit::Experimental::Services::Can::CanErrorCountersChangeHandler handler)
        -> HandlerId override;
    void RemoveErrorCountersChangeHandler(HandlerId handlerId) override;

    void SendFrame(const CanFrame& frame,
                   const SilKit::Experimental::Services::Can::CanTransmitOptions& transmitOptions,
                   void* userContext) override;

    void SetTransmitQueueConfiguration(
        const SilKit::Experimental::Services::Can::CanTransmitQueueConfiguration& configuration) override;

    auto GetErrorCounters() const -> SilKit::Experimental::Services::Can::CanErrorCounters override;

    void SendErrorFrame(const SilKit::Experimental::Services::Can::CanErrorFrameRequest& errorFrame,
                        void* userContext) override;

    auto AddErrorFrameTransmitHandler(SilKit::Experimental::Services::Can::CanErrorFrameTransmitHandler handler)
        -> HandlerId override;
    void RemoveErrorFrameTransmitHandler(HandlerId handlerId) override;

    auto AddFrameWithChecksumsHandler(SilKit::Experimental::Services::Can::CanFrameWithChecksumsHandler handler,
                                      DirectionMask directionMask) -> HandlerId override;
    void RemoveFrameWithChecksumsHandler(HandlerId handlerId) override;

    // IMsgForCanController
    void ReceiveMsg(const IServiceEndpoint* from, const Services::Can::WireCanFrameEvent& msg) override;
    void ReceiveMsg(const IServiceEndpoint* from, const Services::Can::CanControllerStatus& msg) override;
    void ReceiveMsg(const IServiceEndpoint* from, const Services::Can::CanFrameTransmitEvent& msg) override;
    void ReceiveMsg(const IServiceEndpoint* from, const Services::Can::WireCanErrorFrameEvent& msg) override;
    void ReceiveMsg(const IServiceEndpoint* from, const Services::Can::WireCanErrorCountersChangeEvent& msg) override;
    void ReceiveMsg(const IServiceEndpoint* from, const Services::Can::WireCanErrorFrameTransmitEvent& msg) override;

    //ITraceMessageSource
    inline void AddSink(ITraceMessageSink* sink, SilKit::Config::NetworkType networkType) override;

    // IServiceEndpoint
    inline void SetServiceDescriptor(const Core::ServiceDescriptor& serviceDescriptor) override;
    inline auto GetServiceDescriptor() const -> const Core::ServiceDescriptor& override;

    // IReplayDataController
    void ReplayMessage(const SilKit::IReplayMessage* message) override;

public:
    // ----------------------------------------
    // Public methods

    void RegisterServiceDiscovery();

    // Expose the simulated/trivial mode for unit tests
    void SetDetailedBehavior(const Core::ServiceDescriptor& remoteServiceDescriptor);
    void SetTrivialBehavior();

    auto GetState() -> CanControllerState;

    auto GetTracer() -> Tracer*;

private:
    // ----------------------------------------
    // private data types

    template <typename MsgT>
    using FilterT = std::function<bool(const MsgT& msg)>;

    template <typename MsgT>
    struct FilteredCallback
    {
        CallbackT<MsgT> callback;
        FilterT<MsgT> filter;

        void operator()(ICanController* controller, const MsgT& msg) const
        {
            if (!filter || filter(msg))
            {
                callback(controller, msg);
            }
        }
    };

private:
    // ----------------------------------------
    // private methods
    void ChangeControllerMode(CanControllerState state);

    void SendFrameImpl(const CanFrame& frame, uint32_t maxTransmitAttempts, void* userContext);

    template <typename MsgT>
    HandlerId AddHandler(CallbackT<MsgT> handler, FilterT<MsgT> filter = nullptr);

    template <typename MsgT>
    bool RemoveHandler(HandlerId handlerId);

    template <typename MsgT>
    void CallHandlers(const MsgT& msg);

    auto IsRelevantNetwork(const Core::ServiceDescriptor& remoteServiceDescriptor) const -> bool;
    auto AllowReception(const IServiceEndpoint* from) const -> bool;

    template <typename MsgT>
    inline void SendMsg(MsgT&& msg);

    // IReplayDataProvider Implementation
    void ReplaySend(const IReplayMessage* replayMessage);
    void ReplayReceive(const IReplayMessage* replayMessage);

private:
    // ----------------------------------------
    // private members
    Core::IParticipantInternal* _participant = nullptr;
    Config::CanController _config;
    SimBehavior _simulationBehavior;
    Core::ServiceDescriptor _serviceDescriptor;
    Tracer _tracer;
    bool _replayActive{false};
    Services::Logging::ILoggerInternal* _logger;
    Services::Logging::LogOnceFlag _logOnce;

    CanControllerState _controllerState = CanControllerState::Uninit;
    CanErrorState _errorState = CanErrorState::NotAvailable;
    CanConfigureBaudrate _baudRate = {0, 0, 0};

    template <typename MsgT>
    using FilteredCallbacks = Util::SynchronizedHandlers<FilteredCallback<MsgT>>;

    std::tuple<FilteredCallbacks<CanFrameEvent>, FilteredCallbacks<CanStateChangeEvent>,
               FilteredCallbacks<CanErrorStateChangeEvent>, FilteredCallbacks<CanFrameTransmitEvent>,
               FilteredCallbacks<SilKit::Experimental::Services::Can::CanErrorFrameEvent>,
               FilteredCallbacks<SilKit::Experimental::Services::Can::CanErrorCountersChangeEvent>,
               FilteredCallbacks<SilKit::Experimental::Services::Can::CanErrorFrameTransmitEvent>,
               FilteredCallbacks<SilKit::Experimental::Services::Can::CanFrameEventWithChecksums>>
        _callbacks;

    //! Number of registered frame handlers with checksums; lets the frame reception skip them without locking
    std::atomic<size_t> _checksumHandlerCount{0};

    //! The error counters as of the last change reported by a network simulator
    mutable std::mutex _errorCountersMutex;
    SilKit::Experimental::Services::Can::CanErrorCounters _errorCounters{};
};

// ================================================================================
//  Inline Implementations
// ================================================================================

void CanController::AddSink(ITraceMessageSink* sink, SilKit::Config::NetworkType /*networkType*/)
{
    _tracer.AddSink(GetServiceDescriptor(), *sink);
}

void CanController::SetServiceDescriptor(const Core::ServiceDescriptor& serviceDescriptor)
{
    _serviceDescriptor = serviceDescriptor;
}

auto CanController::GetServiceDescriptor() const -> const Core::ServiceDescriptor&
{
    return _serviceDescriptor;
}

inline auto CanController::GetTracer() -> Tracer*
{
    return &_tracer;
}

} // namespace Can
} // namespace Services
} // namespace SilKit
