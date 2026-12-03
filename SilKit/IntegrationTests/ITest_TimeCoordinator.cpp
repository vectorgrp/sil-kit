// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <future>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "ITestFixture.hpp"

#include "silkit/SilKit.hpp"
#include "silkit/services/orchestration/all.hpp"
#include "silkit/experimental/participant/ParticipantExtensions.hpp"
#include "silkit/experimental/services/orchestration/TimeSyncServiceExtensions.hpp"
#include "silkit/vendor/CreateSilKitRegistry.hpp"

using namespace std::chrono_literals;

namespace std {
namespace chrono {
inline std::ostream& operator<<(std::ostream& out, const nanoseconds& timestamp)
{
    return out << timestamp.count() << "ns";
}
} // namespace chrono
} // namespace std

namespace {

using namespace SilKit::Tests;
using namespace SilKit::Services::Orchestration;

using Steps = std::vector<std::pair<std::chrono::nanoseconds, std::chrono::nanoseconds>>;

struct ParticipantParams
{
    std::string name;
    std::chrono::nanoseconds stepSize{1ms};
    bool isTimeCoordinator{false};
    bool asyncStepHandler{false};
    std::optional<bool> dynamicSimulationStep{};

    // Result: executed simulation steps (now, duration)
    Steps steps{};
};

auto MakeParticipantConfiguration(const ParticipantParams& params) -> std::string
{
    std::string timeSynchronization;
    if (params.isTimeCoordinator)
    {
        timeSynchronization += R"("TimeCoordinator":true)";
    }
    if (params.dynamicSimulationStep.has_value())
    {
        timeSynchronization += timeSynchronization.empty() ? "" : ",";
        timeSynchronization += R"("DynamicSimulationStep":)";
        timeSynchronization += params.dynamicSimulationStep.value() ? "true" : "false";
    }
    return R"({"Logging":{"Sinks":[{"Type":"File","Level":"Trace","LogName":"TimeCoordinator_)" + params.name
           + R"("}]},"Experimental":{"TimeSynchronization":{)" + timeSynchronization + "}}}";
}

//! Checks the defining property of the virtual time synchronization: a participant executes its step at 'now' only
//! if every other participant has completed all its steps that start before 'now'.
class CausalityChecker
{
public:
    void OnStepStarted(const std::string& name, std::chrono::nanoseconds now)
    {
        std::lock_guard<std::mutex> lock{_mx};
        for (const auto& other : _completedUntil)
        {
            if (other.first != name && other.second < now)
            {
                _violations.push_back(name + " started step at " + std::to_string(now.count()) + "ns while "
                                      + other.first + " only completed until "
                                      + std::to_string(other.second.count()) + "ns");
            }
        }
    }

    void OnStepCompleted(const std::string& name, std::chrono::nanoseconds now, std::chrono::nanoseconds duration)
    {
        std::lock_guard<std::mutex> lock{_mx};
        _completedUntil[name] = now + duration;
    }

    //! Participants that take part in the check from the start
    void Register(const std::string& name)
    {
        std::lock_guard<std::mutex> lock{_mx};
        _completedUntil.emplace(name, 0ns);
    }

    void Reset()
    {
        std::lock_guard<std::mutex> lock{_mx};
        _completedUntil.clear();
        _violations.clear();
    }

    auto Violations() -> std::vector<std::string>
    {
        std::lock_guard<std::mutex> lock{_mx};
        return _violations;
    }

private:
    std::mutex _mx;
    std::map<std::string, std::chrono::nanoseconds> _completedUntil;
    std::vector<std::string> _violations;
};

struct ITest_TimeCoordinator : ITest_SimTestHarness
{
    using ITest_SimTestHarness::ITest_SimTestHarness;

    void RunTestSetup(std::vector<ParticipantParams>& participantsParams, std::chrono::nanoseconds stopAt)
    {
        std::vector<std::string> participantNames;
        for (const auto& params : participantsParams)
        {
            participantNames.push_back(params.name);
            causality.Register(params.name);
        }
        SetupFromParticipantList(participantNames, /*enableInternalSystemMonitorTimeSync=*/false);

        std::mutex mx;
        for (auto& params : participantsParams)
        {
            auto&& simParticipant = _simTestHarness->GetParticipant(params.name, MakeParticipantConfiguration(params));
            auto* lifecycleService = simParticipant->GetOrCreateLifecycleService();
            auto* timeSyncService = simParticipant->GetOrCreateTimeSyncService();

            auto handler = [this, &params, &mx, lifecycleService, timeSyncService, stopAt](auto now, auto duration) {
                if (now >= stopAt)
                {
                    lifecycleService->Stop("stopping the test");
                    return;
                }

                causality.OnStepStarted(params.name, now);
                {
                    std::lock_guard<std::mutex> lock{mx};
                    params.steps.emplace_back(now, duration);
                }

                if (params.asyncStepHandler)
                {
                    std::thread{[this, &params, timeSyncService, now, duration] {
                        causality.OnStepCompleted(params.name, now, duration);
                        timeSyncService->CompleteSimulationStep();
                    }}.detach();
                }
                else
                {
                    causality.OnStepCompleted(params.name, now, duration);
                }
            };

            if (params.asyncStepHandler)
            {
                timeSyncService->SetSimulationStepHandlerAsync(handler, params.stepSize);
            }
            else
            {
                timeSyncService->SetSimulationStepHandler(handler, params.stepSize);
            }
        }

        ASSERT_TRUE(_simTestHarness->Run(10s)) << "SimTestHarness should terminate without timeout";
    }

    void ExpectContiguousSteps(const ParticipantParams& params, std::chrono::nanoseconds stopAt)
    {
        ASSERT_FALSE(params.steps.empty()) << params.name << " did not execute any step";
        auto expectedNow = 0ns;
        for (const auto& step : params.steps)
        {
            EXPECT_EQ(step.first, expectedNow) << params.name;
            expectedNow = step.first + step.second;
        }
        EXPECT_GE(expectedNow, stopAt) << params.name;
    }

    void ExpectNoCausalityViolations()
    {
        for (const auto& violation : causality.Violations())
        {
            ADD_FAILURE() << violation;
        }
    }

    //! An autonomous participant hops on into a simulation with a time coordinator, runs some steps and hops off.
    //! With secondCandidate, P2 is also configured as time coordinator and is chosen (smaller name).
    void RunHopOnHopOff(bool secondCandidate);

    CausalityChecker causality;
};

auto MixedStepSizeParticipants(std::optional<std::string> timeCoordinatorName) -> std::vector<ParticipantParams>
{
    std::vector<ParticipantParams> participants{
        {"P1", 1ms}, {"P2", 2ms}, {"P3", 3ms}, {"P4", 5ms}, {"P5", 7ms},
    };
    for (auto& p : participants)
    {
        p.isTimeCoordinator = (timeCoordinatorName == p.name);
    }
    return participants;
}

// With a time coordinator, exactly the same simulation steps must be executed as with P2P synchronization
TEST_F(ITest_TimeCoordinator, time_coordinator_steps_match_p2p_steps)
{
    const auto stopAt = 50ms;

    auto p2p = MixedStepSizeParticipants(std::nullopt);
    RunTestSetup(p2p, stopAt);
    ExpectNoCausalityViolations();

    // Fresh checker and harness for the second run
    causality.Reset();

    auto withTimeCoordinator = MixedStepSizeParticipants("P3");
    RunTestSetup(withTimeCoordinator, stopAt);
    ExpectNoCausalityViolations();

    ASSERT_EQ(p2p.size(), withTimeCoordinator.size());
    for (size_t i = 0; i < p2p.size(); ++i)
    {
        ExpectContiguousSteps(withTimeCoordinator[i], stopAt);
        EXPECT_EQ(p2p[i].steps, withTimeCoordinator[i].steps) << withTimeCoordinator[i].name;
    }
}

TEST_F(ITest_TimeCoordinator, time_coordinator_with_async_step_handlers)
{
    const auto stopAt = 50ms;
    auto participants = MixedStepSizeParticipants("P1");
    participants[1].asyncStepHandler = true;
    participants[3].asyncStepHandler = true;
    participants[0].asyncStepHandler = true;

    RunTestSetup(participants, stopAt);
    ExpectNoCausalityViolations();
    for (const auto& p : participants)
    {
        ExpectContiguousSteps(p, stopAt);
    }
}

// Dynamic step sizes: every step is aligned to the minimal step among all participants, also with a time coordinator
TEST_F(ITest_TimeCoordinator, time_coordinator_with_dynamic_step_sizes)
{
    const auto stopAt = 30ms;
    std::vector<ParticipantParams> participants{{"P1", 1ms}, {"P2", 2ms}, {"P3", 3ms}};
    for (auto& p : participants)
    {
        p.dynamicSimulationStep = true;
    }
    participants[2].isTimeCoordinator = true;

    RunTestSetup(participants, stopAt);
    ExpectNoCausalityViolations();
    for (const auto& p : participants)
    {
        ExpectContiguousSteps(p, stopAt);
        for (const auto& step : p.steps)
        {
            EXPECT_EQ(step.second, 1ms) << p.name << " at " << step.first;
        }
    }
}

void ITest_TimeCoordinator::RunHopOnHopOff(bool secondCandidate)
{
    const auto stopAt = 200ms;
    const auto hopOnAt = 50ms;
    const auto hopOffAt = 100ms;
    const auto stepSize = 10ms;

    std::vector<ParticipantParams> participants{{"TimeCoordinator", stepSize, true, true},
                                                {"P2", stepSize, secondCandidate}};
    for (auto& p : participants)
    {
        causality.Register(p.name);
    }
    SetupFromParticipantList({"TimeCoordinator", "P2"}, /*enableInternalSystemMonitorTimeSync=*/false);

    std::mutex mx;
    std::condition_variable cv;
    Steps joinerSteps;
    bool joinerStepped{false};
    std::atomic<bool> joinerStarted{false};
    std::thread joinerThread;

    auto runJoiner = [&] {
        auto config = SilKit::Config::ParticipantConfigurationFromString(
            MakeParticipantConfiguration(ParticipantParams{"Joiner", stepSize}));
        auto participant = SilKit::CreateParticipant(config, "Joiner", _registryUri);
        auto* lifecycleService = participant->CreateLifecycleService({OperationMode::Autonomous});
        auto* timeSyncService = lifecycleService->CreateTimeSyncService();
        timeSyncService->SetSimulationStepHandler(
            [&, lifecycleService](auto now, auto duration) {
            if (now >= hopOffAt)
            {
                lifecycleService->Stop("hop off");
                return;
            }
            std::lock_guard<std::mutex> lock{mx};
            joinerSteps.emplace_back(now, duration);
            joinerStepped = true;
            cv.notify_all();
        }, stepSize);

        auto finalState = lifecycleService->StartLifecycle();
        EXPECT_EQ(finalState.wait_for(10s), std::future_status::ready);
    };

    for (auto& params : participants)
    {
        auto&& simParticipant = _simTestHarness->GetParticipant(params.name, MakeParticipantConfiguration(params));
        auto* lifecycleService = simParticipant->GetOrCreateLifecycleService();
        auto* timeSyncService = simParticipant->GetOrCreateTimeSyncService();

        auto handler = [&, lifecycleService, timeSyncService](auto now, auto duration) {
            if (now >= stopAt)
            {
                lifecycleService->Stop("stopping the test");
                return;
            }
            causality.OnStepStarted(params.name, now);
            {
                std::lock_guard<std::mutex> lock{mx};
                params.steps.emplace_back(now, duration);
            }

            if (!params.asyncStepHandler)
            {
                causality.OnStepCompleted(params.name, now, duration);
                return;
            }

            // The time coordinator holds the time at hopOnAt until the joiner has executed its hop-on step
            std::thread{[&, now, duration, timeSyncService] {
                if (now == hopOnAt)
                {
                    joinerThread = std::thread{runJoiner};
                    joinerStarted = true;
                    std::unique_lock<std::mutex> lock{mx};
                    cv.wait_for(lock, 10s, [&] { return joinerStepped; });
                }
                causality.OnStepCompleted(params.name, now, duration);
                timeSyncService->CompleteSimulationStep();
            }}.detach();
        };

        if (params.asyncStepHandler)
        {
            timeSyncService->SetSimulationStepHandlerAsync(handler, params.stepSize);
        }
        else
        {
            timeSyncService->SetSimulationStepHandler(handler, params.stepSize);
        }
    }

    ASSERT_TRUE(_simTestHarness->Run(30s)) << "SimTestHarness should terminate without timeout";
    ASSERT_TRUE(joinerStarted);
    joinerThread.join();

    ExpectNoCausalityViolations();
    for (const auto& p : participants)
    {
        ExpectContiguousSteps(p, stopAt);
    }

    // The joiner started at the current simulation time and followed it in lockstep until it hopped off
    ASSERT_FALSE(joinerSteps.empty());
    EXPECT_EQ(joinerSteps.front().first, hopOnAt);
    auto expectedNow = hopOnAt;
    for (const auto& step : joinerSteps)
    {
        EXPECT_EQ(step.first, expectedNow);
        expectedNow += stepSize;
    }
    EXPECT_EQ(expectedNow, hopOffAt);
}

TEST_F(ITest_TimeCoordinator, autonomous_hop_on_hop_off)
{
    RunHopOnHopOff(false);
}

// The joiner must follow the chosen time coordinator, not just any participant that is configured as one
TEST_F(ITest_TimeCoordinator, autonomous_hop_on_hop_off_with_two_candidates)
{
    RunHopOnHopOff(true);
}

// Several participants are configured as time coordinator: exactly one is chosen, the steps are the same as with P2P
TEST_F(ITest_TimeCoordinator, several_candidates_choose_one_time_coordinator)
{
    const auto stopAt = 50ms;

    auto p2p = MixedStepSizeParticipants(std::nullopt);
    RunTestSetup(p2p, stopAt);
    ExpectNoCausalityViolations();
    causality.Reset();

    // P2 has the smallest name of the candidates, but is not created first
    auto withCandidates = MixedStepSizeParticipants(std::nullopt);
    for (auto& p : withCandidates)
    {
        p.isTimeCoordinator = (p.name == "P2" || p.name == "P4" || p.name == "P5");
    }
    std::reverse(withCandidates.begin(), withCandidates.end());
    RunTestSetup(withCandidates, stopAt);
    ExpectNoCausalityViolations();

    std::map<std::string, Steps> p2pSteps;
    for (const auto& p : p2p)
    {
        p2pSteps[p.name] = p.steps;
    }
    for (const auto& p : withCandidates)
    {
        ExpectContiguousSteps(p, stopAt);
        EXPECT_EQ(p2pSteps[p.name], p.steps) << p.name;
    }
}

// ----------------------------------------
// Participants that start in a particular order
// ----------------------------------------

auto Config(const std::string& json = "") -> std::shared_ptr<SilKit::Config::IParticipantConfiguration>
{
    return SilKit::Config::ParticipantConfigurationFromString(json);
}

const std::string timeCoordinatorConfig = R"({"Experimental":{"TimeSynchronization":{"TimeCoordinator":true}}})";

struct ITest_TimeCoordinatorStartup : testing::Test
{
    void SetUp() override
    {
        registry = SilKit::Vendor::Vector::CreateSilKitRegistry(Config());
        registryUri = registry->StartListening("silkit://localhost:0");
        controller = SilKit::CreateParticipant(Config(), "Controller", registryUri);
        systemController = SilKit::Experimental::Participant::CreateSystemController(controller.get());
    }

    std::unique_ptr<SilKit::Vendor::Vector::ISilKitRegistry> registry;
    std::string registryUri;
    std::unique_ptr<SilKit::IParticipant> controller;
    SilKit::Experimental::Services::Orchestration::ISystemController* systemController{nullptr};
};

// The coordinated time coordinator C waits in ServicesCreated for the required participant P2. Meanwhile, the
// autonomous participant A starts, follows C and reports its first step before C is chosen as time coordinator.
TEST_F(ITest_TimeCoordinatorStartup, autonomous_participant_starts_before_the_time_coordinator_is_chosen)
{
    systemController->SetWorkflowConfiguration({{"C", "P2"}});
    std::atomic<int> cSteps{0}, aSteps{0}, p2Steps{0};

    auto c = SilKit::CreateParticipant(Config(timeCoordinatorConfig), "C", registryUri);
    auto* cLifecycle = c->CreateLifecycleService({OperationMode::Coordinated});
    cLifecycle->CreateTimeSyncService()->SetSimulationStepHandler([&](auto now, auto) {
        ++cSteps;
        if (now >= 20ms)
        {
            cLifecycle->Stop("done");
        }
    }, 1ms);
    auto cFinal = cLifecycle->StartLifecycle();
    std::this_thread::sleep_for(300ms);

    auto a = SilKit::CreateParticipant(Config(), "A", registryUri);
    auto* aLifecycle = a->CreateLifecycleService({OperationMode::Autonomous});
    aLifecycle->CreateTimeSyncService()->SetSimulationStepHandler([&](auto, auto) { ++aSteps; }, 1ms);
    auto aFinal = aLifecycle->StartLifecycle();
    std::this_thread::sleep_for(500ms);

    auto p2 = SilKit::CreateParticipant(Config(), "P2", registryUri);
    auto* p2Lifecycle = p2->CreateLifecycleService({OperationMode::Coordinated});
    p2Lifecycle->CreateTimeSyncService()->SetSimulationStepHandler([&](auto, auto) { ++p2Steps; }, 1ms);
    auto p2Final = p2Lifecycle->StartLifecycle();

    const auto status = cFinal.wait_for(5s);
    EXPECT_EQ(status, std::future_status::ready) << "the simulation did not finish";
    EXPECT_GT(cSteps, 0);
    EXPECT_GT(p2Steps, 0);
    EXPECT_GT(aSteps, 0);

    aLifecycle->Stop("cleanup");
    if (status != std::future_status::ready)
    {
        systemController->AbortSimulation();
    }
    cFinal.wait_for(5s);
    p2Final.wait_for(5s);
    aFinal.wait_for(5s);
}

// An already running participant without time synchronization (e.g. a bridge or a logger) discovers the candidates in
// an order that differs from the choice. It must not abort the simulation.
TEST_F(ITest_TimeCoordinatorStartup, participant_without_time_synchronization_does_not_abort)
{
    systemController->SetWorkflowConfiguration({{"Alpha", "Zulu"}});

    auto observer = SilKit::CreateParticipant(Config(), "Observer", registryUri);
    auto* observerLifecycle = observer->CreateLifecycleService({OperationMode::Autonomous});
    auto observerFinal = observerLifecycle->StartLifecycle();
    std::this_thread::sleep_for(300ms);

    std::atomic<int> steps{0};
    auto zulu = SilKit::CreateParticipant(Config(timeCoordinatorConfig), "Zulu", registryUri);
    auto* zuluLifecycle = zulu->CreateLifecycleService({OperationMode::Coordinated});
    zuluLifecycle->CreateTimeSyncService()->SetSimulationStepHandler([&](auto now, auto) {
        ++steps;
        if (now >= 20ms)
        {
            zuluLifecycle->Stop("done");
        }
    }, 1ms);
    auto zuluFinal = zuluLifecycle->StartLifecycle();
    std::this_thread::sleep_for(300ms);

    auto alpha = SilKit::CreateParticipant(Config(timeCoordinatorConfig), "Alpha", registryUri);
    auto* alphaLifecycle = alpha->CreateLifecycleService({OperationMode::Coordinated});
    alphaLifecycle->CreateTimeSyncService()->SetSimulationStepHandler([&](auto, auto) { ++steps; }, 1ms);
    auto alphaFinal = alphaLifecycle->StartLifecycle();

    const auto status = zuluFinal.wait_for(5s);
    EXPECT_EQ(status, std::future_status::ready) << "the simulation did not finish";
    if (status == std::future_status::ready)
    {
        EXPECT_EQ(zuluFinal.get(), ParticipantState::Shutdown);
    }
    EXPECT_GT(steps, 0);

    if (status != std::future_status::ready)
    {
        systemController->AbortSimulation();
    }
    observerLifecycle->Stop("cleanup");
    alphaFinal.wait_for(5s);
    observerFinal.wait_for(5s);
}

// The OtherSimulationStepsCompletedHandler is not supported with a time coordinator. The simulation is aborted when the
// time coordinator is chosen, and every participant reaches its final state.
TEST_F(ITest_TimeCoordinatorStartup, other_simulation_steps_completed_handler_aborts_the_simulation)
{
    systemController->SetWorkflowConfiguration({{"C", "P2"}});
    std::atomic<int> steps{0};

    auto c = SilKit::CreateParticipant(Config(timeCoordinatorConfig), "C", registryUri);
    auto* cLifecycle = c->CreateLifecycleService({OperationMode::Coordinated});
    cLifecycle->CreateTimeSyncService()->SetSimulationStepHandler([&](auto, auto) { ++steps; }, 1ms);

    auto p2 = SilKit::CreateParticipant(Config(), "P2", registryUri);
    auto* p2Lifecycle = p2->CreateLifecycleService({OperationMode::Coordinated});
    auto* p2TimeSync = p2Lifecycle->CreateTimeSyncService();
    p2TimeSync->SetSimulationStepHandlerAsync([&](auto, auto) { ++steps; }, 1ms);
    SilKit::Experimental::Services::Orchestration::AddOtherSimulationStepsCompletedHandler(p2TimeSync, [] {});

    auto cFinal = cLifecycle->StartLifecycle();
    auto p2Final = p2Lifecycle->StartLifecycle();

    const auto p2Status = p2Final.wait_for(5s);
    const auto cStatus = cFinal.wait_for(5s);
    EXPECT_EQ(p2Status, std::future_status::ready) << "P2 did not reach a final state";
    EXPECT_EQ(cStatus, std::future_status::ready) << "C did not reach a final state";
    EXPECT_EQ(steps, 0);

    if (p2Status != std::future_status::ready || cStatus != std::future_status::ready)
    {
        systemController->AbortSimulation();
        cFinal.wait_for(5s);
        p2Final.wait_for(5s);
    }
}

} // namespace
