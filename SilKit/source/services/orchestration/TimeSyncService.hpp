// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include <future>
#include <tuple>
#include <map>
#include <atomic>
#include <optional>
#include <set>

#include "silkit/services/orchestration/ITimeSyncService.hpp"

#include "services/orchestration/IMsgForTimeSyncService.hpp"
#include "core/internal/IParticipantInternal.hpp"
#include "services/orchestration/LifecycleService.hpp"
#include "config/ParticipantConfiguration.hpp"
#include "util/PerformanceMonitor.hpp"
#include "services/orchestration/TimeProvider.hpp"
#include "services/orchestration/TimeConfiguration.hpp"
#include "services/orchestration/TimeCoordinator.hpp"
#include "services/orchestration/WatchDog.hpp"
#include "services/metrics/Metrics.hpp"
#include "services/logging/LogFunctions.hpp"

namespace SilKit {
namespace Services {
namespace Orchestration {

//forward declarations
class SynchronizedVirtualTimeProvider;
class TimeConfiguration;

struct ITimeSyncPolicy;

class TimeSyncService
    : public ITimeSyncService
    , public IMsgForTimeSyncService
    , public Core::IServiceEndpoint
{
public:
    // ----------------------------------------
    // Public Data Types
public:
    // ----------------------------------------
    // Constructors, Destructor, and Assignment
    TimeSyncService(Core::IParticipantInternal* participant, ITimeProvider* timeProvider,
                    const Config::HealthCheck& healthCheckConfig, LifecycleService* lifecycleService,
                    double animationFactor = 0);

    ~TimeSyncService();

public:
    // ----------------------------------------
    // Public Methods
    // ITimeSyncService
    auto State() const -> ParticipantState;
    void SetSimulationStepHandler(SimulationStepHandler task, std::chrono::nanoseconds initialStepSize) override;
    void SetSimulationStepHandlerAsync(SimulationStepHandler task, std::chrono::nanoseconds initialStepSize) override;
    void CompleteSimulationStep() override;

    void ReceiveMsg(const IServiceEndpoint* from, const NextSimTask& task) override;
    auto Now() const -> std::chrono::nanoseconds override;

    // Used by Policies
    template <class MsgT>
    void SendMsg(MsgT&& msg) const;
    void ExecuteSimStep(std::chrono::nanoseconds timePoint, std::chrono::nanoseconds duration);

    // Get the instance of the internal ITimeProvider that is updated with our simulation time
    void InitializeTimeSyncPolicy(bool isSynchronizingVirtualTime);
    void ResetTime();
    void ConfigureTimeProvider(Orchestration::TimeProviderKind timeProviderKind);
    void StartTime();
    void StopTime();

    // IServiceEndpoint
    inline void SetServiceDescriptor(const Core::ServiceDescriptor& serviceDescriptor) override;
    inline auto GetServiceDescriptor() const -> const Core::ServiceDescriptor& override;

    bool IsSynchronizingVirtualTime();

    // To add other participants in unit tests
    auto GetTimeConfiguration() -> TimeConfiguration*;

    bool ParticipantHasAutonomousSynchronousCapability(const std::string& participantName) const;
    bool AbortHopOnForCoordinatedParticipants() const;

    auto StopRequested() const -> bool;
    auto PauseRequested() const -> bool;

    void RequestNextStep();

    auto IsCoupledToWallClock() const -> bool;
    auto GetCurrentWallClockSyncPoint() const -> std::chrono::nanoseconds;

    bool IsBlocking() const;
    void StartWallClockCouplingThread(std::chrono::nanoseconds startTimeOffset);

    auto AddOtherSimulationStepsCompletedHandler(std::function<void()> handler) -> HandlerId;
    void RemoveOtherSimulationStepsCompletedHandler(HandlerId handlerId);
    void InvokeOtherSimulationStepsCompletedHandlers();
    //! Logs an error and aborts the simulation if an OtherSimulationStepsCompletedHandler is set: it is not
    //! supported with a time coordinator. Returns true if aborted.
    bool AbortIfOtherSimulationStepsCompletedHandlerIsSet(const std::string& timeCoordinatorName);

    //! Configure the tri-state dynamic-step-size preference from participant configuration:
    //! true = enable locally and advertise the request to peers; false = hard opt-out;
    //! std::nullopt (default) = follow the network (enable if any peer advertises the request).
    void ConfigureDynamicStepSize(std::optional<bool> configured);

    //! Configure this participant as a candidate for the central time coordinator
    //! (Experimental.TimeSynchronization.TimeCoordinator). Must be called before the lifecycle is started.
    void ConfigureTimeCoordinatorCandidate(bool isCandidate);
    //! True if this participant was chosen as the time coordinator.
    bool IsTimeCoordinator() const;

    //! Choose the time coordinator among all known candidates. Called when all participants have replied after
    //! ServicesCreated: then the TimeSyncService descriptors of all coordinated participants are known, so every
    //! participant chooses the same one. Calling it again has no effect.
    void ResolveTimeCoordinator();

    //! The time coordinator among the candidates (participant name -> uses the coordinated lifecycle):
    //! the smallest name among the coordinated candidates; otherwise a single autonomous candidate.
    //! Empty if there is no candidate. std::nullopt if there are several autonomous candidates only (no robust choice).
    static auto ChooseTimeCoordinator(const std::map<std::string, bool>& candidates) -> std::optional<std::string>;

    //! Send our next simulation step: broadcast (P2P), to the time coordinator only, or into the local time
    //! coordinator (if this participant is the time coordinator).
    void SendNextSimTask(const NextSimTask& task);

private:
    // ----------------------------------------
    // private methods

    //! Recomputes whether dynamic step sizes are active from the local preference and the set of
    //! peers currently advertising the request, and pushes the result into the TimeConfiguration.
    void RecomputeDynamicStepEnabled();

    //! Creates the _timeSyncPolicy. Returns true if the call assigned the _timeSyncPolicy, and false if it was already
    //! assigned before.
    bool SetupTimeSyncPolicy(bool isSynchronizingVirtualTime);

    inline auto GetTimeSyncPolicy() const -> ITimeSyncPolicy*;
    //! Like GetTimeSyncPolicy, but returns nullptr instead of throwing if the policy is not set yet.
    auto TryGetTimeSyncPolicy() const -> ITimeSyncPolicy*;

    //! Sends a grant of the local time coordinator to its recipients. The grant for ourselves is applied locally.
    void DispatchGrant(std::optional<TimeCoordinator::GrantDispatch> dispatch);
    void BecomeTimeCoordinator();
    void OnTimeCoordinatorCreated(const std::string& timeCoordinatorName);
    //! A candidate was discovered. Before the time coordinator is chosen, it is only recorded. Afterwards, it is
    //! adopted if there is no time coordinator yet, or it must not change the choice. Returns false if aborted.
    bool OnTimeCoordinatorCandidateCreated(const std::string& participantName, bool coordinatedLifecycle);
    auto AllTimeCoordinatorCandidates() const -> std::map<std::string, bool>;
    //! Returns true if the removed participant was the chosen time coordinator.
    bool OnTimeCoordinatorRemoved(const std::string& timeCoordinatorName);
    bool ParticipantHasTimeCoordinationCapability(const std::string& participantName) const;

    void StopWallClockCouplingThread();
    void HybridWait(std::chrono::nanoseconds targetWaitDuration);

    void LogicalSimStepCompleted(std::chrono::duration<double, std::milli> logicalSimStepExecutionTimeMs);

    //! Switching between the synchronous and the asynchronous simulation step handler is only supported before
    //! LifecycleService::StartLifecycle() is called. Afterwards, only a handler of the same kind may be set.
    //! Throws a StateError otherwise.
    void ThrowIfSimulationStepHandlerKindChangeIsNotAllowed(bool newHandlerIsBlocking) const;

private:
    // ----------------------------------------
    // private members
    Core::IParticipantInternal* _participant{nullptr};
    Core::ServiceDescriptor _serviceDescriptor{};
    LifecycleService* _lifecycleService{nullptr};
    Services::Logging::ILoggerInternal* _logger{nullptr};
    ITimeProvider* _timeProvider{nullptr};
    TimeConfiguration _timeConfiguration;

    VSilKit::ICounterMetric* _simStepCounterMetric;
    VSilKit::IStatisticMetric* _simStepHandlerExecutionTimeStatisticMetric;
    VSilKit::IStatisticMetric* _simStepCompletionTimeStatisticMetric;
    VSilKit::IStatisticMetric* _simStepWaitingTimeStatisticMetric;
    std::chrono::duration<double, std::milli> _lastHandlerExecutionTimeMs;

    mutable std::mutex _timeSyncPolicyMx;
    std::shared_ptr<ITimeSyncPolicy> _timeSyncPolicy{nullptr};

    std::vector<std::string> _requiredParticipants;

    std::atomic<bool> _isSynchronizingVirtualTime{false};
    bool _timeSyncConfigured{false};

    SimulationStepHandler _simTask;
    std::future<void> _asyncResult;

    Util::PerformanceMonitor _simStepHandlerExecTimeMonitor;
    Util::PerformanceMonitor _simStepCompletionTimeMonitor;
    Util::PerformanceMonitor _waitTimeMonitor;
    WatchDog _watchDog;
    bool _isCoupledToWallClock{false};
    std::thread _wallClockCouplingThread;
    std::atomic<std::chrono::nanoseconds::rep> _currentWallClockSyncPointNs{0};
    double _animationFactor{0};
    std::atomic<bool> _wallClockCouplingThreadRunning{false};
    std::atomic<bool> _wallClockReachedBeforeCompletion{false};

    Util::SynchronizedHandlers<std::function<void()>> _otherSimulationStepsCompletedHandlers;

    // Dynamic simulation step sizes: local tri-state preference from config and the set of peers
    // currently advertising the request. Guarded by _dynamicStepMx because the service-discovery
    // handler (network thread) and ConfigureDynamicStepSize (setup thread) both touch them.
    mutable std::mutex _dynamicStepMx;
    std::optional<bool> _dynamicStepConfig;
    std::set<std::string> _dynamicStepPeers;
    // Ensures the "enabled by a remote participant" notice is logged only once.
    Services::Logging::LogOnceFlag _dynamicStepRemoteLogOnce;

    // Time coordinator. If this participant is the time coordinator, _timeCoordinator holds the next steps of
    // all synchronized participants (including our own) and issues the grants. Otherwise, _timeCoordinatorName is the
    // time coordinator we follow (empty: P2P synchronization). Guarded by _timeCoordinatorMx.
    std::atomic<bool> _isTimeCoordinator{false};
    TimeCoordinator _timeCoordinator;
    mutable std::mutex _timeCoordinatorMx;
    std::string _timeCoordinatorName;
    // Candidates: participants that set Experimental.TimeSynchronization.TimeCoordinator. Peers map to whether they
    // use the coordinated lifecycle. Guarded by _timeCoordinatorMx.
    std::atomic<bool> _isTimeCoordinatorCandidate{false};
    bool _ownLifecycleIsCoordinated{false};
    std::map<std::string, bool> _timeCoordinatorCandidates;
    bool _timeCoordinatorResolved{false};
    std::optional<NextSimTask> _lastSentNextSimTask;

};

// ================================================================================
//  Inline Implementations
// ================================================================================
template <class MsgT>
void TimeSyncService::SendMsg(MsgT&& msg) const
{
    _participant->SendMsg(this, std::forward<MsgT>(msg));
}

void TimeSyncService::SetServiceDescriptor(const Core::ServiceDescriptor& serviceDescriptor)
{
    _serviceDescriptor = serviceDescriptor;
}

auto TimeSyncService::GetServiceDescriptor() const -> const Core::ServiceDescriptor&
{
    return _serviceDescriptor;
}

auto TimeSyncService::GetTimeSyncPolicy() const -> ITimeSyncPolicy*
{
    std::unique_lock<decltype(_timeSyncPolicyMx)> lock{_timeSyncPolicyMx};
    if (_timeSyncPolicy == nullptr)
    {
        throw LogicError{"TimeSyncPolicy is not set"};
    }
    return _timeSyncPolicy.get();
}

} // namespace Orchestration
} // namespace Services
} // namespace SilKit
