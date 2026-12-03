// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include <string>
#include <chrono>
#include <map>
#include <mutex>

#include "core/internal/OrchestrationDatatypes.hpp"
#include "services/logging/LoggerMessage.hpp"

namespace SilKit {
namespace Services {
namespace Orchestration {

using namespace std::chrono_literals;
class TimeConfiguration
{
public: //Ctor
    TimeConfiguration(Logging::ILoggerInternal* logger);

public: //Methods
    void SetBlockingMode(bool blocking);
    void AddSynchronizedParticipant(const std::string& otherParticipantName);
    bool RemoveSynchronizedParticipant(const std::string& otherParticipantName);
    auto GetSynchronizedParticipantNames() -> std::vector<std::string>;
    //! The last received NextSimTask of every synchronized participant (timePoint -1ns: none received yet).
    auto GetSynchronizedParticipantTasks() const -> std::map<std::string, NextSimTask>;
    void OnReceiveNextSimStep(const std::string& participantName, NextSimTask nextStep);
    void AdvanceTimeStep();
    auto CurrentSimStep() const -> NextSimTask;
    auto NextSimStep() const -> NextSimTask;
    bool OtherParticipantHasLowerTimepoint() const;
    void Initialize();
    bool IsBlocking() const;

    bool ShouldResendNextSimStep();

    // Returns true (only once) in the step the actual hop-on happened
    bool IsHopOn();
    bool HoppedOn();

    void SetStepDuration(std::chrono::nanoseconds duration);

    void SetDynamicStepSizeEnabled(bool enabled);
    bool IsDynamicStepSizeEnabled() const;

    //! Follow a time coordinator: the time coordinator's grant becomes the only entry this
    //! participant waits for. Entries of other synchronized participants are dropped and ignored from now on.
    void SetTimeCoordinator(const std::string& timeCoordinatorName);
    bool IsFollowingTimeCoordinator() const;

private: //Methods
    // Computes the minimal step duration that keeps this participant aligned with the earliest next
    // timepoint among all other synchronized participants. The caller must already hold _mx (this is
    // only invoked from AdvanceTimeStep); it deliberately does not lock so it stays reentrant there.
    auto GetMinimalAlignedDuration() const -> std::chrono::nanoseconds;

private: //Members
    mutable std::mutex _mx;
    using Lock = std::unique_lock<decltype(_mx)>;
    NextSimTask _currentTask;
    NextSimTask _myNextTask;
    std::map<std::string, NextSimTask> _otherNextTasks;
    bool _blocking;

    // Name of the time coordinator whose grants this participant follows (empty: P2P synchronization).
    std::string _timeCoordinatorName;

    bool _hoppedOn = false;
    Logging::ILoggerInternal* _logger;

    // When enabled, each simulation step is shortened ("aligned") to the minimal duration among all
    // synchronized participants (see GetMinimalAlignedDuration / AdvanceTimeStep). Disabled by default;
    // can be turned on via Experimental.TimeSynchronization.DynamicSimulationStep.
    bool _dynamicStepSizeEnabled{false};
};

} // namespace Orchestration
} // namespace Services
} // namespace SilKit
