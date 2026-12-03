// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include <future>
#include <functional>
#include <atomic>

#include "silkit/services/orchestration/string_utils.hpp"
#include "silkit/services/orchestration/ISystemMonitor.hpp"

#include "services/orchestration/TimeSyncService.hpp"
#include "core/service/IServiceDiscovery.hpp"
#include "services/logging/LoggerMessage.hpp"
#include "util/SynchronizedHandlers.hpp"
#include "util/Assert.hpp"
#include "core/vasio/VAsioCapabilities.hpp"

using namespace std::chrono_literals;

namespace {
#ifdef _WIN32
auto GetDefaultTimerResolution() -> std::chrono::nanoseconds
{
    return 16ms;
}
#else
auto GetDefaultTimerResolution() -> std::chrono::nanoseconds
{
    return 1ms;
}
#endif
} // namespace

namespace SilKit {
namespace Services {
namespace Orchestration {

struct ITimeSyncPolicy
{
public:
    virtual ~ITimeSyncPolicy() = default;
    virtual void Initialize() = 0;
    virtual void RequestNextStep() = 0;
    virtual void SetSimStepCompleted() = 0;
    virtual auto IsExecutingSimStep() -> bool = 0;
    virtual void ReceiveNextSimTask(const std::string& fromParticipantName, const NextSimTask& task) = 0;
    virtual void ProcessSimulationTimeUpdate() = 0;
};

//! brief Synchronization policy for unsynchronized participants
struct UnsynchronizedPolicy : public ITimeSyncPolicy
{
public:
    UnsynchronizedPolicy() {}
    void Initialize() override {}
    void RequestNextStep() override {}
    void SetSimStepCompleted() override {}
    auto IsExecutingSimStep() -> bool override
    {
        return false;
    }
    void ReceiveNextSimTask(const std::string& /*fromParticipantName*/, const NextSimTask& /*task*/) override {}
    void ProcessSimulationTimeUpdate() override {};
};

//! brief Synchronization policy of the VAsio middleware
struct SynchronizedPolicy : public ITimeSyncPolicy
{
public:
    SynchronizedPolicy(TimeSyncService& controller, Core::IParticipantInternal* participant,
                       TimeConfiguration* configuration)
        : _controller(controller)
        , _participant(participant)
        , _configuration(configuration)
    {
    }

    void Initialize() override
    {
        _configuration->Initialize();
    }

    void SetSimStepCompleted() override
    {
        // after completing the SimTask in Async mode, reset the _isExecutingSimStep guard
        _isExecutingSimStep = false;
    }

    auto IsExecutingSimStep() -> bool override
    {
        return _isExecutingSimStep;
    }

    void RequestNextStep() override
    {
        // ensure that calls to Stop()/Pause() in a SimTask won't send out a new step and eventually call the SimTask again
        if (_controller.State() == ParticipantState::Running && !_controller.StopRequested()
            && !_controller.PauseRequested())
        {
            if (_lastSentNextSimTask
                != _configuration->NextSimStep().timePoint) // Prevent sending same step more than once
            {
                _lastSentNextSimTask = _configuration->NextSimStep().timePoint;
                _controller.SendNextSimTask(_configuration->NextSimStep());
            }
            // Bootstrap checked execution, in case there is no other participant.
            // Else, checked execution is initiated when we receive their NextSimTask messages.
            _participant->ExecuteDeferred([this]() { this->ProcessSimulationTimeUpdate(); });
        }
    }

    void ReceiveNextSimTask(const std::string& fromParticipantName, const NextSimTask& task) override
    {
        _configuration->OnReceiveNextSimStep(fromParticipantName, task);

        switch (_controller.State())
        {
        case ParticipantState::Invalid:
            [[fallthrough]];
        case ParticipantState::ServicesCreated:
            [[fallthrough]];
        case ParticipantState::CommunicationInitializing:
            [[fallthrough]];
        case ParticipantState::CommunicationInitialized:
            [[fallthrough]];
        case ParticipantState::ReadyToRun:
            return;
        case ParticipantState::Paused:
            [[fallthrough]];
        case ParticipantState::Running:
            ProcessSimulationTimeUpdate();
            return;
        case ParticipantState::Stopping:
            [[fallthrough]];
        case ParticipantState::Stopped:
            [[fallthrough]];
        case ParticipantState::Error:
            [[fallthrough]];
        case ParticipantState::ShuttingDown:
            [[fallthrough]];
        case ParticipantState::Shutdown:
            return;
        default:
            _participant->GetLifecycleService()->ReportError("Received NextSimTask in state ParticipantState::"
                                                             + to_string(_controller.State()));
            return;
        }
    }

    void ProcessSimulationTimeUpdate() override
    {
        // Check if we meet the conditions to trigger our local time advancement
        if (IsTimeAdvancePossible())
        {
            if (IsSimStepSync())
            {
                AdvanceTimeSimStepSync();
            }
            else
            {
                AdvanceTimeSimStepAsync();
            }
        }
    }

private:
    bool IsSimStepSync() const
    {
        return _configuration->IsBlocking();
    }

    bool IsTimeAdvancePossible()
    {
        // Deferred execution of this callback was initiated, but simulation stopped/paused in the meantime
        if (_controller.State() != ParticipantState::Running)
        {
            return false;
        }

        // State check is not enough is user called Stop() in the SimTask and directly receives a NextSimTask
        if (_controller.StopRequested() || _controller.PauseRequested())
        {
            return false;
        }

        // Another coordinated participant has disconnected without gracefully shutting down
        if (static_cast<LifecycleService*>(_participant->GetLifecycleService())->GetOperationMode()
                == OperationMode::Coordinated
            && _participant->GetSystemMonitor()->SystemState() == SystemState::Error)
        {
            return false;
        }

        // No other participant has a lower time point
        if (_configuration->OtherParticipantHasLowerTimepoint())
        {
            return false;
        }

        // With real-time sync, the time advance is not possible if less then current real-time.
        if (_controller.IsCoupledToWallClock())
        {
            if (_configuration->NextSimStep().timePoint > _controller.GetCurrentWallClockSyncPoint())
            {
                return false;
            }
        }

        // No other participant has a lower time point: It is our turn
        return true;
    }

    void AdvanceTimeSimStepSync()
    {
        AdvanceTimeAndExecuteSimStep();

        // If paused, don't request the next sim step. This happens in LifecycleService::Continue()
        if (!_controller.PauseRequested())
        {
            // With real-time sync, the participant must signal his readiness for the next step only if the real-time has actually passed.
            if (!_controller.IsCoupledToWallClock())
            {
                // The synchronous SimStep API creates the nextSimTask message automatically after the callback.
                RequestNextStep();
            }
        }
    }

    void AdvanceTimeSimStepAsync()
    {
        // when running in Async mode, set the _isExecutingSimStep guard
        // which will be cleared in CompleteSimulationStep()
        auto test = false;
        auto newval = true;
        if (!_isExecutingSimStep.compare_exchange_strong(test, newval))
        {
            //_isExecutingSimStep was not modified, it was already true

            _controller.InvokeOtherSimulationStepsCompletedHandlers();

            return;
        }

        AdvanceTimeAndExecuteSimStep();

        // Do nothing until a user calls CompleteSimulationStep()
        // This ensures that only one async SimStep is executed until completed by the user
    }

    void AdvanceTimeAndExecuteSimStep()
    {
        if (_controller.State() == ParticipantState::Paused || _controller.State() == ParticipantState::Running)
        {
            if (!_hopOnEvaluated)
            {
                _hopOnEvaluated = true;
                if (_configuration->IsHopOn())
                {
                    if (_controller.AbortHopOnForCoordinatedParticipants())
                    {
                        // Prevent that the sim task is triggered
                        return;
                    }
                }
                if (_controller.IsCoupledToWallClock())
                {
                    // Start the wall clock coupling thread, possibly with an offset in case of an hop-on.
                    _controller.StartWallClockCouplingThread(_configuration->NextSimStep().timePoint);
                }
            }

            // update the current and next sim. step timestamps
            _configuration->AdvanceTimeStep();
            // Execute the simulation step callback with the current simulation time
            auto currentStep = _configuration->CurrentSimStep();
            _controller.ExecuteSimStep(currentStep.timePoint, currentStep.duration);
        }
    }

    std::atomic<bool> _isExecutingSimStep{false};
    TimeSyncService& _controller;
    std::chrono::nanoseconds _lastSentNextSimTask{-1ns};
    Core::IParticipantInternal* _participant;
    TimeConfiguration* _configuration;
    bool _hopOnEvaluated = false;
};

TimeSyncService::TimeSyncService(Core::IParticipantInternal* participant, ITimeProvider* timeProvider,
                                 const Config::HealthCheck& healthCheckConfig, LifecycleService* lifecycleService,
                                 double animationFactor)
    : _participant{participant}
    , _lifecycleService{lifecycleService}
    , _logger{participant->GetLoggerInternal()}
    , _timeProvider{timeProvider}
    , _timeConfiguration{participant->GetLoggerInternal()}
    , _simStepCounterMetric{participant->GetMetricsManager()->GetCounter({"SimStepCount"})}
    , _simStepHandlerExecutionTimeStatisticMetric{participant->GetMetricsManager()->GetStatistic(
          {"SimStep", "execution_duration", "[s]"})}
    , _simStepCompletionTimeStatisticMetric{participant->GetMetricsManager()->GetStatistic(
          {"SimStep", "completion_duration", "[s]"})}
    , _simStepWaitingTimeStatisticMetric{participant->GetMetricsManager()->GetStatistic(
          {"SimStep", "waiting_duration", "[s]"})}
    , _watchDog{healthCheckConfig}
    , _animationFactor{animationFactor}
{
    _isCoupledToWallClock = _animationFactor != 0.0;
    if (_isCoupledToWallClock)
    {
        _logger->MakeMessage(Logging::Level::Debug, TopicOf(*this))
        .SetMessage("Coupled to the local wall clock with animation factor")
        .AddKeyValue(Logging::Keys::animationFactor, _animationFactor)
        .Dispatch();
    }

    _watchDog.SetWarnHandler([logger = _logger, type = this](std::chrono::milliseconds timeout) {
        const auto timeoutMs = std::chrono::duration_cast<std::chrono::duration<double, std::milli>>(timeout).count();

        logger->MakeMessage(Logging::Level::Warn, TopicOf(*type))
            .SetMessage("SimStep did not finish within soft time limit. Timeout detected after {} ms", timeoutMs)
            .AddKeyValue(Logging::Keys::timeoutTime, timeoutMs)
            .Dispatch();
    });
    _watchDog.SetErrorHandler([this](std::chrono::milliseconds timeout) {
        std::stringstream buffer;
        buffer << "SimStep did not finish within hard time limit. Timeout detected after "
               << std::chrono::duration_cast<std::chrono::duration<double, std::milli>>(timeout).count() << "ms";
        _lifecycleService->ReportError(buffer.str());
    });

    ConfigureTimeProvider(TimeProviderKind::NoSync);

    participant->GetServiceDiscovery()->RegisterServiceDiscoveryHandler(
        [&](auto discoveryEventType, const Core::ServiceDescriptor& descriptor) {
        if (descriptor.GetServiceType() == Core::ServiceType::InternalController)
        {
            std::string controllerType;
            descriptor.GetSupplementalDataItem(Core::Discovery::controllerType, controllerType);
            if (controllerType == Core::Discovery::controllerTypeTimeSyncService)
            {
                auto descriptorParticipantName = descriptor.GetParticipantName();
                if (descriptorParticipantName == _participant->GetParticipantName())
                {
                    // ignore self
                    return;
                }

                std::string timeSyncActive;
                descriptor.GetSupplementalDataItem(Core::Discovery::timeSyncActive, timeSyncActive);

                // Track whether this peer requests dynamic simulation step sizes. Unless this
                // participant is a hard opt-out, its dynamic stepping follows any advertising peer.
                std::string peerDynamicStep;
                descriptor.GetSupplementalDataItem(Core::Discovery::timeSyncDynamicStepSize, peerDynamicStep);
                {
                    std::lock_guard<std::mutex> lock{_dynamicStepMx};
                    if (discoveryEventType == Core::Discovery::ServiceDiscoveryEvent::Type::ServiceCreated
                        && peerDynamicStep == "1")
                    {
                        _dynamicStepPeers.insert(descriptorParticipantName);
                    }
                    else if (discoveryEventType == Core::Discovery::ServiceDiscoveryEvent::Type::ServiceRemoved)
                    {
                        _dynamicStepPeers.erase(descriptorParticipantName);
                    }
                }
                RecomputeDynamicStepEnabled();

                if (timeSyncActive == "1")
                {
                    std::string peerIsTimeCoordinator;
                    descriptor.GetSupplementalDataItem(Core::Discovery::timeSyncIsTimeCoordinator, peerIsTimeCoordinator);

                    if (discoveryEventType == Core::Discovery::ServiceDiscoveryEvent::Type::ServiceCreated)
                    {
                        // Check capabilities of newly discovered participants.
                        // This might happen before TimeSyncService and LifecycleService are finally configured,
                        // so this check happens also in TimeSyncService::StartTime()
                        if (!ParticipantHasAutonomousSynchronousCapability(descriptorParticipantName))
                        {
                            _participant->GetSystemController()->AbortSimulation();
                            return;
                        }

                        if (peerIsTimeCoordinator == "1")
                        {
                            std::string peerLifecycleIsCoordinated;
                            descriptor.GetSupplementalDataItem(Core::Discovery::timeSyncLifecycleIsCoordinated,
                                                               peerLifecycleIsCoordinated);
                            if (!OnTimeCoordinatorCandidateCreated(descriptorParticipantName,
                                                                   peerLifecycleIsCoordinated == "1"))
                            {
                                return;
                            }
                            // A candidate is also a synchronized participant, continue below
                        }

                        if (IsTimeCoordinator())
                        {
                            if (!ParticipantHasTimeCoordinationCapability(descriptorParticipantName))
                            {
                                _participant->GetSystemController()->AbortSimulation();
                                return;
                            }

                            _logger->MakeMessage(Logging::Level::Debug, TopicOf(*this))
                                .SetMessage("Participant is added to the time synchronization of the time coordinator")
                                .AddKeyValue(Logging::Keys::participantName, descriptorParticipantName)
                                .Dispatch();

                            // A late joiner receives the current grant to start at the current simulation time.
                            DispatchGrant(_timeCoordinator.AddParticipant(descriptorParticipantName));
                            return;
                        }

                        if (_timeConfiguration.IsFollowingTimeCoordinator())
                        {
                            // The time coordinator grants our time advances, other peers are irrelevant
                            return;
                        }

                        _logger->MakeMessage(Logging::Level::Debug, TopicOf(*this))
                            .SetMessage("Participant is added to the distributed time synchronization")
                            .AddKeyValue(Logging::Keys::participantName, descriptorParticipantName)
                            .Dispatch();

                        _timeConfiguration.AddSynchronizedParticipant(descriptorParticipantName);

                        // If our time has advanced, we just added a late-joining participant.
                        if (_timeConfiguration.CurrentSimStep().timePoint >= 0ns)
                        {
                            // Resend our NextSimTask again because it is not assured that the late-joiner has seen our last update.
                            // At this point, the late-joiner will receive it because its TimeSyncPolicy is configured when the
                            // discovery arrives that triggered this handler.
                            _logger->MakeMessage(Logging::Level::Debug, TopicOf(*this))
                                .SetMessage("Participant is joining an already running simulation. Resending our NextSimTask.")
                                .Dispatch();

                            if (GetTimeSyncPolicy()->IsExecutingSimStep())
                            {
                                _logger->MakeMessage(Logging::Level::Debug, TopicOf(*this))
                                    .SetMessage("Sending currently executing simulation step")
                                    .Dispatch();
                                SendMsg(_timeConfiguration.CurrentSimStep());
                            }
                            else
                            {
                                _logger->MakeMessage(Logging::Level::Debug, TopicOf(*this))
                                    .SetMessage("Sending next simulation step")
                                    .Dispatch();
                                SendMsg(_timeConfiguration.NextSimStep());
                            }
                        }
                    }
                    else if (discoveryEventType == Core::Discovery::ServiceDiscoveryEvent::Type::ServiceRemoved)
                    {
                        if (peerIsTimeCoordinator == "1")
                        {
                            {
                                std::lock_guard<std::mutex> lock{_timeCoordinatorMx};
                                _timeCoordinatorCandidates.erase(descriptorParticipantName);
                            }
                            if (OnTimeCoordinatorRemoved(descriptorParticipantName))
                            {
                                return;
                            }
                            // A candidate that was not chosen leaves like any other synchronized participant
                        }

                        if (IsTimeCoordinator())
                        {
                            _logger->MakeMessage(Logging::Level::Debug, TopicOf(*this))
                                .SetMessage("Participant is no longer part of the time synchronization of the time coordinator")
                                .AddKeyValue(Logging::Keys::participantName, descriptorParticipantName)
                                .Dispatch();

                            // The removed participant might have been the one holding back the time
                            DispatchGrant(_timeCoordinator.RemoveParticipant(descriptorParticipantName));
                            return;
                        }

                        if (_timeConfiguration.IsFollowingTimeCoordinator())
                        {
                            return;
                        }

                        // Other participant hopped off
                        if (_timeConfiguration.RemoveSynchronizedParticipant(descriptorParticipantName))
                        {
                             _logger->MakeMessage(Logging::Level::Debug, TopicOf(*this))
                                .SetMessage("TimeSyncService: Participant is no longer part of the distributed time synchronization.")
                                .AddKeyValue(Logging::Keys::participantName, descriptorParticipantName)
                                .Dispatch();

                            if (_timeSyncPolicy)
                            {
                                // _otherNextTasks has changed, check if our sim task is due
                                GetTimeSyncPolicy()->ProcessSimulationTimeUpdate();
                            }
                        }
                    }
                }
            }
        }
    });
}

TimeSyncService::~TimeSyncService()
{
    StopWallClockCouplingThread();
}

bool TimeSyncService::IsSynchronizingVirtualTime()
{
    return _isSynchronizingVirtualTime;
}

auto TimeSyncService::State() const -> ParticipantState
{
    return _lifecycleService->State();
}

auto TimeSyncService::StopRequested() const -> bool
{
    return _lifecycleService->StopRequested();
}
auto TimeSyncService::PauseRequested() const -> bool
{
    return _lifecycleService->PauseRequested();
}

auto TimeSyncService::IsCoupledToWallClock() const -> bool
{
    return _isCoupledToWallClock;
}

void TimeSyncService::RequestNextStep()
{
    _participant->ExecuteDeferred([this] { GetTimeSyncPolicy()->RequestNextStep(); });
}

void TimeSyncService::ThrowIfSimulationStepHandlerKindChangeIsNotAllowed(bool newHandlerIsBlocking) const
{
    // Re-registering a handler of the same kind is the supported way to change the step size at runtime.
    if (newHandlerIsBlocking != IsBlocking() && _lifecycleService && _lifecycleService->IsLifecycleStarted())
    {
        const char* from = newHandlerIsBlocking ? "asynchronous" : "synchronous";
        const char* to = newHandlerIsBlocking ? "synchronous" : "asynchronous";
        throw SilKit::StateError{std::string{"Cannot switch from the "} + from + " to the " + to
                                 + " simulation step handler after LifecycleService::StartLifecycle() was called."};
    }
}

void TimeSyncService::SetSimulationStepHandler(SimulationStepHandler task, std::chrono::nanoseconds initialStepSize)
{
    ThrowIfSimulationStepHandlerKindChangeIsNotAllowed(true);

    _simTask = std::move(task);
    _timeConfiguration.SetBlockingMode(true);
    _timeConfiguration.SetStepDuration(initialStepSize);
}

void TimeSyncService::SetSimulationStepHandlerAsync(SimulationStepHandler task,
                                                    std::chrono::nanoseconds initialStepSize)
{
    ThrowIfSimulationStepHandlerKindChangeIsNotAllowed(false);

    _simTask = std::move(task);
    _timeConfiguration.SetBlockingMode(false);
    _timeConfiguration.SetStepDuration(initialStepSize);
}

bool TimeSyncService::SetupTimeSyncPolicy(bool isSynchronizingVirtualTime)
{
    std::lock_guard<decltype(_timeSyncPolicyMx)> lock{_timeSyncPolicyMx};

    if (_timeSyncPolicy != nullptr)
    {
        return false;
    }

    _timeSyncConfigured = true;
    if (isSynchronizingVirtualTime)
    {
        _timeSyncPolicy = std::make_shared<SynchronizedPolicy>(*this, _participant, &_timeConfiguration);
    }
    else
    {
        _timeSyncPolicy = std::make_shared<UnsynchronizedPolicy>();
    }

    return true;
}

void TimeSyncService::ReceiveMsg(const IServiceEndpoint* from, const NextSimTask& task)
{
    const auto& participantName = from->GetServiceDescriptor().GetParticipantName();

    if (IsTimeCoordinator())
    {
        // As time coordinator, a received NextSimTask is a participant's report, not a constraint for our own step.
        if (!_timeCoordinator.HasParticipant(participantName))
        {
            _logger->MakeMessage(Logging::Level::Error, TopicOf(*this))
                .SetMessage("Time coordinator received NextSimTask from unknown participant {}", participantName)
                .AddKeyValue(Logging::Keys::participantName, participantName)
                .Dispatch();
            return;
        }
        DispatchGrant(_timeCoordinator.UpdateNextSimTask(participantName, task));
        return;
    }

    const auto timeSyncPolicy = TryGetTimeSyncPolicy();
    if (timeSyncPolicy != nullptr)
    {
        timeSyncPolicy->ReceiveNextSimTask(participantName, task);
    }
    else
    {
        _logger->MakeMessage(Logging::Level::Trace, TopicOf(*this))
            .SetMessage("Received NextSimTask from participant \'{}\' but TimeSyncPolicy is not yet configured",
                        participantName)
            .AddKeyValue(Logging::Keys::participantName, participantName)
            .Dispatch();
    }
}

void TimeSyncService::ExecuteSimStep(std::chrono::nanoseconds timePoint, std::chrono::nanoseconds duration)
{
    SILKIT_ASSERT(_simTask);
    using DoubleMSecs = std::chrono::duration<double, std::milli>;
    using DoubleSecs = std::chrono::duration<double>;

    _waitTimeMonitor.StopMeasurement();
    const auto waitingDuration = _waitTimeMonitor.CurrentDuration();
    const auto waitingDurationS = std::chrono::duration_cast<DoubleSecs>(waitingDuration);

    _logger->MakeMessage(Logging::Level::Trace, TopicOf(*this))
        .SetMessage("Starting next Simulation Step.")
        .AddKeyValue(Logging::Keys::waitingTime, std::chrono::duration_cast<DoubleMSecs>(_waitTimeMonitor.CurrentDuration()).count())
        .AddKeyValue(Logging::Keys::virtualTimeNS, timePoint.count())
        .Dispatch();

    if (_waitTimeMonitor.SampleCount() > 1)
    {
        // skip the first sample, since it was never 'started' (it is always the current epoch of the underlying clock)
        _simStepWaitingTimeStatisticMetric->Take(waitingDurationS.count());
    }

    _timeProvider->SetTime(timePoint, duration);

    _simStepHandlerExecTimeMonitor.StartMeasurement();
    _watchDog.Start();
    _simTask(timePoint, duration);
    _watchDog.Reset();

    _simStepHandlerExecTimeMonitor.StopMeasurement();
    if (!IsBlocking())
    {
        _simStepCompletionTimeMonitor.StartMeasurement();
    }

    // Timing and metrics of the handler execution time
    const auto executionDuration = _simStepHandlerExecTimeMonitor.CurrentDuration();
    const auto executionDurationMs = std::chrono::duration_cast<DoubleMSecs>(executionDuration);
    const auto executionDurationS = std::chrono::duration_cast<DoubleSecs>(executionDuration);
    _simStepHandlerExecutionTimeStatisticMetric->Take(executionDurationS.count());
    _lastHandlerExecutionTimeMs = executionDurationMs;

    if (IsBlocking())
    {
        // With the blocking SimulationStepHandler, the logical sim step ends here
        LogicalSimStepCompleted(executionDurationMs);
    }
}

void TimeSyncService::LogicalSimStepCompleted(std::chrono::duration<double, std::milli> logicalSimStepTimeMs)
{
    _simStepCounterMetric->Add(1);
 
    _logger->MakeMessage(Logging::Level::Trace, TopicOf(*this))
        .SetMessage("Finished Simulation Step.")
        .AddKeyValue(Logging::Keys::executionTime, logicalSimStepTimeMs.count())
        .AddKeyValue(Logging::Keys::virtualTimeNS, Now().count())
        .Dispatch();

    _waitTimeMonitor.StartMeasurement();
}

void TimeSyncService::CompleteSimulationStep()
{
    if (!GetTimeSyncPolicy()->IsExecutingSimStep())
    {
        auto lm = _logger->MakeMessage(Logging::Level::Debug, TopicOf(*this))
                      .SetMessage("CompleteSimulationStep: calling _timeSyncPolicy->RequestNextStep")
                      .Dispatch();

        lm.SetLevel(Logging::Level::Warn)
            .SetMessage("CompleteSimulationStep() was called before the simulation step handler was invoked.")
            .Dispatch();
    }
    else
    {
        _logger->MakeMessage(Logging::Level::Debug, TopicOf(*this))
            .SetMessage("CompleteSimulationStep()")
            .Dispatch();
    }

    _participant->ExecuteDeferred([this] {
        // Timing and metrics of the completion time
        using DoubleMSecs = std::chrono::duration<double, std::milli>;
        using DoubleSecs = std::chrono::duration<double>;
        _simStepCompletionTimeMonitor.StopMeasurement();
        const auto completionDuration = _simStepCompletionTimeMonitor.CurrentDuration();
        const auto completionDurationMs = std::chrono::duration_cast<DoubleMSecs>(completionDuration);
        const auto completionDurationS = std::chrono::duration_cast<DoubleSecs>(completionDuration);
        _simStepCompletionTimeStatisticMetric->Take(completionDurationS.count());

        // With the SimulationStepHandlerAsync, the sim step ends here
        LogicalSimStepCompleted(_lastHandlerExecutionTimeMs + completionDurationMs);

        GetTimeSyncPolicy()->SetSimStepCompleted();

        // With real-time sync, the next step is requested in the real-time thread. If lagging behind, request also here to catch up.
        if (!_isCoupledToWallClock || _wallClockReachedBeforeCompletion)
        {
            _wallClockReachedBeforeCompletion = false;
            GetTimeSyncPolicy()->RequestNextStep();
        }
    });
}

//! \brief Create a time provider that caches the current simulation time.
void TimeSyncService::InitializeTimeSyncPolicy(bool isSynchronizingVirtualTime)
{
    _isSynchronizingVirtualTime = isSynchronizingVirtualTime;
    _timeProvider->SetSynchronizeVirtualTime(isSynchronizingVirtualTime);

    try
    {
        // create and assign time sync policy
        const auto timeSyncPolicyCreated = SetupTimeSyncPolicy(isSynchronizingVirtualTime);
        if (timeSyncPolicyCreated == false)
        {
            return;
        }

        _serviceDescriptor.SetSupplementalDataItem(SilKit::Core::Discovery::timeSyncActive,
                                                   (isSynchronizingVirtualTime) ? "1" : "0");

        // Advertise to peers whether this participant requests dynamic simulation step sizes for the
        // whole simulation (config == true). Peers that are not a hard opt-out enable it when they see this.
        bool advertiseDynamicStep;
        {
            std::lock_guard<std::mutex> lock{_dynamicStepMx};
            advertiseDynamicStep = (_dynamicStepConfig == std::optional<bool>{true});
        }
        _serviceDescriptor.SetSupplementalDataItem(SilKit::Core::Discovery::timeSyncDynamicStepSize,
                                                   advertiseDynamicStep ? "1" : "0");

        if (_isTimeCoordinatorCandidate && !isSynchronizingVirtualTime)
        {
            _logger->MakeMessage(Logging::Level::Warn, TopicOf(*this))
                .SetMessage("Experimental.TimeSynchronization.TimeCoordinator is ignored because this participant "
                            "does not synchronize its virtual time.")
                .Dispatch();
            _isTimeCoordinatorCandidate = false;
        }
        const bool coordinatedLifecycle =
            _lifecycleService && _lifecycleService->GetOperationMode() == OperationMode::Coordinated;
        {
            std::lock_guard<std::mutex> lock{_timeCoordinatorMx};
            _ownLifecycleIsCoordinated = coordinatedLifecycle;
        }
        _serviceDescriptor.SetSupplementalDataItem(SilKit::Core::Discovery::timeSyncIsTimeCoordinator,
                                                   _isTimeCoordinatorCandidate ? "1" : "0");
        _serviceDescriptor.SetSupplementalDataItem(SilKit::Core::Discovery::timeSyncLifecycleIsCoordinated,
                                                   coordinatedLifecycle ? "1" : "0");
        ResetTime();
    }
    catch (const std::exception& e)
    {
        _logger->MakeMessage(Logging::Level::Critical, TopicOf(*this))
            .SetMessage(e.what())
            .Dispatch();
        throw;
    }
}

void TimeSyncService::ResetTime()
{
    GetTimeSyncPolicy()->Initialize();
}

void TimeSyncService::ConfigureTimeProvider(Orchestration::TimeProviderKind timeProviderKind)
{
    _timeProvider->ConfigureTimeProvider(timeProviderKind);
}

void TimeSyncService::StartTime()
{
    if (_timeSyncConfigured)
    {
        const auto timeSyncPolicy = GetTimeSyncPolicy();
        SILKIT_ASSERT(timeSyncPolicy);
        // Normally done when all participants replied after ServicesCreated, a no-op then
        ResolveTimeCoordinator();

        if (_isSynchronizingVirtualTime)
        {
            // Check if all synchronous participants have the necessary capabilities
            bool missingCapability = false;
            if (IsTimeCoordinator())
            {
                // Our TimeConfiguration only holds our own grant, the participants are known to the time coordinator
                for (auto&& participantName : _timeCoordinator.GetParticipantNames())
                {
                    if (participantName != _participant->GetParticipantName()
                        && (!ParticipantHasAutonomousSynchronousCapability(participantName)
                            || !ParticipantHasTimeCoordinationCapability(participantName)))
                    {
                        missingCapability = true;
                    }
                }
            }
            else
            {
                for (auto&& participantName : _timeConfiguration.GetSynchronizedParticipantNames())
                {
                    if (!ParticipantHasAutonomousSynchronousCapability(participantName))
                    {
                        missingCapability = true;
                    }
                }
            }
            if (missingCapability)
            {
                _participant->GetSystemController()->AbortSimulation();
            }
        }

        // Start the distributed time algorithm by sending our NextSimStep
        GetTimeSyncPolicy()->RequestNextStep();
    }
}

void TimeSyncService::StopTime()
{
    if (_isCoupledToWallClock)
    {
        StopWallClockCouplingThread();
    }
}

auto TimeSyncService::Now() const -> std::chrono::nanoseconds
{
    return _timeProvider->Now();
}

auto TimeSyncService::GetTimeConfiguration() -> TimeConfiguration*
{
    return &_timeConfiguration;
}

bool TimeSyncService::ParticipantHasAutonomousSynchronousCapability(const std::string& participantName) const
{
    if (_lifecycleService && _lifecycleService->GetOperationMode() == OperationMode::Autonomous
        && _lifecycleService->IsTimeSyncActive()
        && !_participant->ParticipantHasCapability(participantName, SilKit::Core::Capabilities::AutonomousSynchronous))
    {
        // We are a participant with autonomous lifecycle and virtual time sync.
        // The remote participant must support this, otherwise Hop-On / Hop-Off will fail.

            _logger->MakeMessage(Logging::Level::Error, TopicOf(*this))
                .SetMessage( "This participant does not support simulations with participants that use an autonomous lifecycle "
                "and virtual time synchronization. Please consider upgrading Participant. Aborting simulation...")
                .AddKeyValue(Logging::Keys::participantName, participantName)
                .Dispatch();
        return false;
    }
    return true;
}

bool TimeSyncService::AbortHopOnForCoordinatedParticipants() const
{
    if (_lifecycleService)
    {
        if (_lifecycleService->GetOperationMode() == OperationMode::Coordinated)
        {
            _logger->MakeMessage(Logging::Level::Error, TopicOf(*this))
                .SetMessage("This participant is running with a coordinated lifecycle and virtual time synchronization and wants "
                "to join an already running simulation. This is not allowed, aborting simulation...")
                .AddKeyValue(Logging::Keys::participantName, _participant->GetParticipantName())
                .Dispatch();
            _participant->GetSystemController()->AbortSimulation();
            return true;
        }
    }
    return false;
}

auto TimeSyncService::GetCurrentWallClockSyncPoint() const -> std::chrono::nanoseconds
{
    return std::chrono::nanoseconds{_currentWallClockSyncPointNs};
}


// Mixture of sleep_for and busy waiting to achieve higher precision sleeps with the low-res windows times
void TimeSyncService::HybridWait(std::chrono::nanoseconds targetWaitDuration)
{
    auto busyWait = [](std::chrono::nanoseconds duration) {
        auto startTime = std::chrono::steady_clock::now();
        while (std::chrono::steady_clock::now() - startTime < duration)
        {
            std::this_thread::yield();
        }
    };

    // By default, Windows timer have a resolution of 15.6ms
    // The effective time that wait_for or sleep_for actually waits will be a step function with steps every 15.6ms
    const auto defaultTimerResolution = GetDefaultTimerResolution();

    if (targetWaitDuration < defaultTimerResolution)
    {
        busyWait(targetWaitDuration);
    }
    else
    {
        auto timeBeforeSleep = std::chrono::steady_clock::now();
        // Wait the share of the targetWaitDuration that we can precisely achieve with the low timer resolution
        auto sleepDuration = targetWaitDuration - defaultTimerResolution;
        std::this_thread::sleep_for(sleepDuration);
        // Busy-wait the remainder
        auto remainder = targetWaitDuration - (std::chrono::steady_clock::now() - timeBeforeSleep);
        busyWait(remainder);
    }
}

void TimeSyncService::StartWallClockCouplingThread(std::chrono::nanoseconds startTimeOffset)
{
    _wallClockCouplingThreadRunning = true;
    _currentWallClockSyncPointNs = startTimeOffset.count();
    _wallClockCouplingThread = std::thread{[this]() {
        SilKit::Util::SetThreadName("SK-WallClkSync");

        const auto startTime = std::chrono::steady_clock::now();
        auto nextAnimatedWallClockSyncPoint = _timeConfiguration.NextSimStep().duration * _animationFactor;

        while (_wallClockCouplingThreadRunning)
        {
            // Wait until the next SimTask is due according to the (animated) wall clock
            auto currentRunDuration = std::chrono::steady_clock::now() - startTime;
            auto durationUntilNextWallClockSyncPoint = nextAnimatedWallClockSyncPoint - currentRunDuration;
            HybridWait(std::chrono::duration_cast<std::chrono::nanoseconds>(durationUntilNextWallClockSyncPoint));

            if (State() == ParticipantState::Running)
            {
                auto duration =
                    std::chrono::duration_cast<std::chrono::nanoseconds>(_timeConfiguration.NextSimStep().duration);
                _currentWallClockSyncPointNs += duration.count();
                nextAnimatedWallClockSyncPoint += duration * _animationFactor;

                if (GetTimeSyncPolicy()->IsExecutingSimStep())
                {
                    // AsyncSimStepHandler not completed? Execution is lagging behind. Don't send the NextSimStep now, but after completion.

                    _logger->MakeMessage(Logging::Level::Warn, TopicOf(*this))
                        .SetMessage("Simulation step was not completed in time to achieve wall clock coupling.")
                        .AddKeyValue(Logging::Keys::participantName, _participant->GetParticipantName())
                        .Dispatch();
                    _wallClockReachedBeforeCompletion = true;
                }
                else
                {
                    _participant->ExecuteDeferred([this]() { GetTimeSyncPolicy()->RequestNextStep(); });
                }
            }
        }
    }};
}

auto TimeSyncService::AddOtherSimulationStepsCompletedHandler(std::function<void()> handler) -> HandlerId
{
    {
        std::lock_guard<std::mutex> lock{_timeCoordinatorMx};
        if (!_timeCoordinatorName.empty())
        {
            throw SilKit::StateError{
                "The OtherSimulationStepsCompletedHandler is not supported when the simulation has a time coordinator "
                "(Experimental.TimeSynchronization.TimeCoordinator)."};
        }
    }
    return _otherSimulationStepsCompletedHandlers.Add(std::move(handler));
}

bool TimeSyncService::AbortIfOtherSimulationStepsCompletedHandlerIsSet(const std::string& timeCoordinatorName)
{
    // With a time coordinator, a participant only learns that it may advance, not when all others have completed
    // its current step. The handler would never be called.
    if (_otherSimulationStepsCompletedHandlers.Size() == 0)
    {
        return false;
    }
    _logger->MakeMessage(Logging::Level::Error, TopicOf(*this))
        .SetMessage("This participant has an OtherSimulationStepsCompletedHandler, which is not supported when the "
                    "simulation has a time coordinator ('{}'). Aborting simulation...",
                    timeCoordinatorName)
        .Dispatch();
    _participant->GetSystemController()->AbortSimulation();
    return true;
}

void TimeSyncService::RemoveOtherSimulationStepsCompletedHandler(HandlerId handlerId)
{
    _otherSimulationStepsCompletedHandlers.Remove(handlerId);
}

void TimeSyncService::InvokeOtherSimulationStepsCompletedHandlers()
{
    _otherSimulationStepsCompletedHandlers.InvokeAll();
}

void TimeSyncService::StopWallClockCouplingThread()
{
    if (_wallClockCouplingThreadRunning)
    {
        _wallClockCouplingThreadRunning = false;
        if (_wallClockCouplingThread.joinable())
        {
            _wallClockCouplingThread.join();
        }
    }
}

bool TimeSyncService::IsBlocking() const
{
    return _timeConfiguration.IsBlocking();
}

void TimeSyncService::ConfigureDynamicStepSize(std::optional<bool> configured)
{
    {
        std::lock_guard<std::mutex> lock{_dynamicStepMx};
        _dynamicStepConfig = configured;
    }
    RecomputeDynamicStepEnabled();
}

void TimeSyncService::RecomputeDynamicStepEnabled()
{
    bool enabled;
    bool enabledByRemote;
    {
        std::lock_guard<std::mutex> lock{_dynamicStepMx};
        // true  -> always on (this participant drives dynamic stepping)
        // false -> hard opt-out, never on
        // absent-> follow the network: on iff at least one peer advertises the request
        const bool isDriver = (_dynamicStepConfig == std::optional<bool>{true});
        const bool isOptOut = (_dynamicStepConfig == std::optional<bool>{false});
        enabledByRemote = (!isDriver && !isOptOut && !_dynamicStepPeers.empty());
        enabled = isDriver || enabledByRemote;
    }
    _timeConfiguration.SetDynamicStepSizeEnabled(enabled);

    // Notify (once) that dynamic stepping was turned on because a remote participant requested it,
    // rather than by this participant's own configuration.
    if (enabledByRemote && !_dynamicStepRemoteLogOnce.WasCalled())
    {
        _logger->MakeMessage(Logging::Level::Info, TopicOf(*this))
            .SetMessage("Dynamic simulation step sizes were enabled because a remote participant requested them. "
                        "Set Experimental.TimeSynchronization.DynamicSimulationStep to false to opt out.")
            .Dispatch();
    }
}


void TimeSyncService::ConfigureTimeCoordinatorCandidate(bool isCandidate)
{
    _isTimeCoordinatorCandidate = isCandidate;
}

auto TimeSyncService::ChooseTimeCoordinator(const std::map<std::string, bool>& candidates)
    -> std::optional<std::string>
{
    // std::map is ordered by name: the first coordinated candidate has the smallest name
    for (auto&& candidate : candidates)
    {
        if (candidate.second)
        {
            return candidate.first;
        }
    }
    if (candidates.size() > 1)
    {
        return std::nullopt;
    }
    return candidates.empty() ? std::string{} : candidates.begin()->first;
}

auto TimeSyncService::AllTimeCoordinatorCandidates() const -> std::map<std::string, bool>
{
    std::lock_guard<std::mutex> lock{_timeCoordinatorMx};
    auto candidates = _timeCoordinatorCandidates;
    if (_isTimeCoordinatorCandidate)
    {
        candidates[_participant->GetParticipantName()] = _ownLifecycleIsCoordinated;
    }
    return candidates;
}

namespace {
auto JoinNames(const std::map<std::string, bool>& candidates) -> std::string
{
    std::string names;
    for (auto&& candidate : candidates)
    {
        names += (names.empty() ? "'" : ", '") + candidate.first + "'";
    }
    return names;
}
} // namespace

void TimeSyncService::ResolveTimeCoordinator()
{
    {
        std::lock_guard<std::mutex> lock{_timeCoordinatorMx};
        if (_timeCoordinatorResolved)
        {
            return;
        }
        _timeCoordinatorResolved = true;
    }

    if (!_isSynchronizingVirtualTime)
    {
        // A participant without virtual time synchronization (e.g., a bridge or a logger) neither follows a time
        // coordinator nor takes part in choosing it
        return;
    }

    const auto candidates = AllTimeCoordinatorCandidates();
    const auto choice = ChooseTimeCoordinator(candidates);
    if (!choice)
    {
        _logger->MakeMessage(Logging::Level::Error, TopicOf(*this))
            .SetMessage("Participants {} are configured as time coordinator, but none of them uses the coordinated "
                        "lifecycle. Among autonomous participants, only one may be configured as time coordinator. "
                        "Aborting simulation...",
                        JoinNames(candidates))
            .Dispatch();
        _participant->GetSystemController()->AbortSimulation();
        return;
    }
    if (choice->empty())
    {
        return; // No candidate: P2P synchronization
    }

    if (AbortIfOtherSimulationStepsCompletedHandlerIsSet(*choice))
    {
        return;
    }

    if (*choice == _participant->GetParticipantName())
    {
        BecomeTimeCoordinator();
        return;
    }

    if (_isTimeCoordinatorCandidate)
    {
        _logger->MakeMessage(Logging::Level::Info, TopicOf(*this))
            .SetMessage("Experimental.TimeSynchronization.TimeCoordinator is set on participants {}; participant "
                        "'{}' was chosen as time coordinator",
                        JoinNames(candidates), *choice)
            .Dispatch();
    }
    OnTimeCoordinatorCreated(*choice);
}

bool TimeSyncService::OnTimeCoordinatorCandidateCreated(const std::string& participantName,
                                                        bool coordinatedLifecycle)
{
    std::string chosenName;
    {
        std::lock_guard<std::mutex> lock{_timeCoordinatorMx};
        _timeCoordinatorCandidates[participantName] = coordinatedLifecycle;
        if (!_timeCoordinatorResolved)
        {
            // Chosen when all participants have replied after ServicesCreated
            return true;
        }
        chosenName = _timeCoordinatorName;
    }

    if (!_isSynchronizingVirtualTime)
    {
        return true;
    }

    if (chosenName.empty())
    {
        // No candidate was known when choosing. Adopt this one, as long as our virtual time has not started.
        if (AbortIfOtherSimulationStepsCompletedHandlerIsSet(participantName))
        {
            return false;
        }
        OnTimeCoordinatorCreated(participantName);
        return true;
    }

    const auto choice = ChooseTimeCoordinator(AllTimeCoordinatorCandidates());
    if (choice && *choice == chosenName)
    {
        _logger->MakeMessage(Logging::Level::Info, TopicOf(*this))
            .SetMessage("Participant '{}' is also configured as time coordinator; participant '{}' stays the time "
                        "coordinator",
                        participantName, chosenName)
            .AddKeyValue(Logging::Keys::participantName, participantName)
            .Dispatch();
        return true;
    }

    _logger->MakeMessage(Logging::Level::Error, TopicOf(*this))
        .SetMessage("Participant '{}' is configured as time coordinator, but joined after participant '{}' was chosen "
                    "as time coordinator. Only coordinated participants, or a single autonomous participant, can be "
                    "chosen robustly. Aborting simulation...",
                    participantName, chosenName)
        .AddKeyValue(Logging::Keys::participantName, participantName)
        .Dispatch();
    _participant->GetSystemController()->AbortSimulation();
    return false;
}

void TimeSyncService::BecomeTimeCoordinator()
{
    const auto& ownName = _participant->GetParticipantName();

    _logger->MakeMessage(Logging::Level::Info, TopicOf(*this))
        .SetMessage("This participant is the time coordinator of the simulation")
        .Dispatch();

    // Peers discovered so far were added to the P2P time synchronization, hand them to the time coordinator.
    // An autonomous participant that started before this choice may already have reported its next step to us,
    // and it does not report that step again: keep its report.
    // All participants are added first, so that no report can be granted while a participant is still missing.
    const auto reportedTasks = _timeConfiguration.GetSynchronizedParticipantTasks();
    for (auto&& entry : reportedTasks)
    {
        _timeCoordinator.AddParticipant(entry.first);
    }
    _timeCoordinator.AddParticipant(ownName);
    for (auto&& entry : reportedTasks)
    {
        if (entry.second.timePoint >= 0ns)
        {
            DispatchGrant(_timeCoordinator.UpdateNextSimTask(entry.first, entry.second));
        }
    }

    {
        std::lock_guard<std::mutex> lock{_timeCoordinatorMx};
        _timeCoordinatorName = ownName;
    }
    // Our own simulation steps follow the grants of our own time coordinator
    _timeConfiguration.SetTimeCoordinator(ownName);
    _isTimeCoordinator = true;
}

bool TimeSyncService::IsTimeCoordinator() const
{
    return _isTimeCoordinator;
}

void TimeSyncService::SendNextSimTask(const NextSimTask& task)
{
    std::string timeCoordinatorName;
    {
        std::lock_guard<std::mutex> lock{_timeCoordinatorMx};
        _lastSentNextSimTask = task;
        timeCoordinatorName = _timeCoordinatorName;
    }

    if (IsTimeCoordinator())
    {
        DispatchGrant(_timeCoordinator.UpdateNextSimTask(_participant->GetParticipantName(), task));
    }
    else if (!timeCoordinatorName.empty())
    {
        _participant->SendMsg(this, timeCoordinatorName, task);
    }
    else
    {
        SendMsg(task);
    }
}

auto TimeSyncService::TryGetTimeSyncPolicy() const -> ITimeSyncPolicy*
{
    std::unique_lock<decltype(_timeSyncPolicyMx)> lock{_timeSyncPolicyMx};
    return _timeSyncPolicy.get();
}

void TimeSyncService::DispatchGrant(std::optional<TimeCoordinator::GrantDispatch> dispatch)
{
    if (!dispatch)
    {
        return;
    }

    const auto& ownName = _participant->GetParticipantName();
    for (auto&& recipient : dispatch->recipients)
    {
        if (recipient == ownName)
        {
            // Deferred to avoid re-entering the simulation step from within RequestNextStep
            _participant->ExecuteDeferred([this, grant = dispatch->grant, ownName] {
                if (auto* timeSyncPolicy = TryGetTimeSyncPolicy())
                {
                    timeSyncPolicy->ReceiveNextSimTask(ownName, grant);
                }
            });
        }
        else
        {
            _participant->SendMsg(this, recipient, dispatch->grant);
        }
    }
}

void TimeSyncService::OnTimeCoordinatorCreated(const std::string& timeCoordinatorName)
{
    std::optional<NextSimTask> lastSentNextSimTask;
    {
        std::lock_guard<std::mutex> lock{_timeCoordinatorMx};
        if (_timeCoordinatorName == timeCoordinatorName)
        {
            return;
        }
        if (!_timeCoordinatorName.empty())
        {
            _logger->MakeMessage(Logging::Level::Error, TopicOf(*this))
                .SetMessage("Participants \'{}\' and \'{}\' are both configured as time coordinator, but only one "
                            "time coordinator is allowed in a simulation. Aborting simulation...",
                            _timeCoordinatorName, timeCoordinatorName)
                .Dispatch();
            _participant->GetSystemController()->AbortSimulation();
            return;
        }
        if (_timeConfiguration.CurrentSimStep().timePoint >= 0ns)
        {
            _logger->MakeMessage(Logging::Level::Error, TopicOf(*this))
                .SetMessage("Time coordinator \'{}\' joined after the virtual time has started. The time coordinator "
                            "must join before the virtual time starts. Aborting simulation...",
                            timeCoordinatorName)
                .AddKeyValue(Logging::Keys::participantName, timeCoordinatorName)
                .Dispatch();
            _participant->GetSystemController()->AbortSimulation();
            return;
        }
        _timeCoordinatorName = timeCoordinatorName;
        lastSentNextSimTask = _lastSentNextSimTask;
    }

    _timeConfiguration.SetTimeCoordinator(timeCoordinatorName);

    _logger->MakeMessage(Logging::Level::Debug, TopicOf(*this))
        .SetMessage("Virtual time is granted by the time coordinator")
        .AddKeyValue(Logging::Keys::participantName, timeCoordinatorName)
        .Dispatch();

    // Our earlier broadcast might have been sent before the time coordinator knew us, report again
    if (lastSentNextSimTask)
    {
        _participant->SendMsg(this, timeCoordinatorName, *lastSentNextSimTask);
    }
}

bool TimeSyncService::OnTimeCoordinatorRemoved(const std::string& timeCoordinatorName)
{
    {
        std::lock_guard<std::mutex> lock{_timeCoordinatorMx};
        if (_timeCoordinatorName != timeCoordinatorName)
        {
            return false;
        }
    }

    // We keep the time coordinator's last grant, so our virtual time stops here.
    const auto state = State();
    const auto level = (state == ParticipantState::Running || state == ParticipantState::Paused)
                           ? Logging::Level::Error
                           : Logging::Level::Debug;
    _logger->MakeMessage(level, TopicOf(*this))
        .SetMessage("The time coordinator left the simulation. The virtual time cannot advance anymore.")
        .AddKeyValue(Logging::Keys::participantName, timeCoordinatorName)
        .Dispatch();
    return true;
}

bool TimeSyncService::ParticipantHasTimeCoordinationCapability(const std::string& participantName) const
{
    if (!_participant->ParticipantHasCapability(participantName, SilKit::Core::Capabilities::TimeCoordination))
    {
        _logger->MakeMessage(Logging::Level::Error, TopicOf(*this))
            .SetMessage("This participant does not support time synchronization via a time coordinator. "
                        " Please consider upgrading the participant. Aborting simulation...")
            .AddKeyValue(Logging::Keys::participantName, participantName)
            .Dispatch();
        return false;
    }
    return true;
}

} // namespace Orchestration
} // namespace Services
} // namespace SilKit
