// REVIEW REPRO (not part of the PR)
#include <atomic>
#include <chrono>
#include <future>
#include <thread>

#include "silkit/SilKit.hpp"
#include "silkit/services/orchestration/all.hpp"
#include "silkit/services/orchestration/string_utils.hpp"
#include <iostream>
#include "silkit/vendor/CreateSilKitRegistry.hpp"
#include "silkit/experimental/participant/ParticipantExtensions.hpp"

#include "gtest/gtest.h"

using namespace std::chrono_literals;
using namespace SilKit::Services::Orchestration;

namespace {

auto Cfg(const std::string& s) { return SilKit::Config::ParticipantConfigurationFromString(s); }

// Coordinated time coordinator C waits in ServicesCreated for the required participant P2. An autonomous
// synchronized participant A starts meanwhile, follows C and reports its first step before C has become coordinator.
TEST(ITest_ReviewRepro, autonomous_follower_starting_before_coordinator_resolves)
{
    auto registry = SilKit::Vendor::Vector::CreateSilKitRegistry(Cfg(""));
    auto uri = registry->StartListening("silkit://localhost:0");

    auto ctrl = SilKit::CreateParticipant(Cfg(""), "Ctrl", uri);
    auto* systemController = SilKit::Experimental::Participant::CreateSystemController(ctrl.get());
    systemController->SetWorkflowConfiguration({{"C", "P2"}});

    std::atomic<int> cSteps{0}, aSteps{0}, p2Steps{0};

    auto c = SilKit::CreateParticipant(Cfg(R"({"Experimental":{"TimeSynchronization":{"TimeCoordinator":true}}})"),
                                       "C", uri);
    auto* cLc = c->CreateLifecycleService({OperationMode::Coordinated});
    cLc->CreateTimeSyncService()->SetSimulationStepHandler([&](auto now, auto) {
        ++cSteps;
        if (now >= 20ms)
            cLc->Stop("done");
    }, 1ms);
    auto cFinal = cLc->StartLifecycle();
    std::this_thread::sleep_for(300ms);

    auto a = SilKit::CreateParticipant(Cfg(""), "A", uri);
    auto* aLc = a->CreateLifecycleService({OperationMode::Autonomous});
    aLc->CreateTimeSyncService()->SetSimulationStepHandler([&](auto, auto) { ++aSteps; }, 1ms);
    auto aFinal = aLc->StartLifecycle();
    std::this_thread::sleep_for(500ms);
    std::cout << "A state before P2 starts: " << to_string(aLc->State()) << std::endl;

    auto p2 = SilKit::CreateParticipant(Cfg(""), "P2", uri);
    auto* p2Lc = p2->CreateLifecycleService({OperationMode::Coordinated});
    p2Lc->CreateTimeSyncService()->SetSimulationStepHandler([&](auto, auto) { ++p2Steps; }, 1ms);
    auto p2Final = p2Lc->StartLifecycle();

    const auto status = cFinal.wait_for(5s);
    std::cout << "steps: C=" << cSteps << " P2=" << p2Steps << " A=" << aSteps << std::endl;
    EXPECT_EQ(status, std::future_status::ready) << "simulation did not finish: deadlock";
    EXPECT_GT(aSteps, 0);

    aLc->Stop("cleanup");
    if (status != std::future_status::ready)
    {
        systemController->AbortSimulation();
    }
    cFinal.wait_for(5s);
    p2Final.wait_for(5s);
    aFinal.wait_for(5s);
}

// Same, without time coordinator: P2P baseline
TEST(ITest_ReviewRepro, baseline_p2p)
{
    auto registry = SilKit::Vendor::Vector::CreateSilKitRegistry(Cfg(""));
    auto uri = registry->StartListening("silkit://localhost:0");
    auto ctrl = SilKit::CreateParticipant(Cfg(""), "Ctrl", uri);
    auto* systemController = SilKit::Experimental::Participant::CreateSystemController(ctrl.get());
    systemController->SetWorkflowConfiguration({{"C", "P2"}});
    std::atomic<int> cSteps{0}, aSteps{0}, p2Steps{0};
    auto c = SilKit::CreateParticipant(Cfg(""), "C", uri);
    auto* cLc = c->CreateLifecycleService({OperationMode::Coordinated});
    cLc->CreateTimeSyncService()->SetSimulationStepHandler([&](auto now, auto) {
        ++cSteps;
        if (now >= 20ms)
            cLc->Stop("done");
    }, 1ms);
    auto cFinal = cLc->StartLifecycle();
    std::this_thread::sleep_for(300ms);
    auto a = SilKit::CreateParticipant(Cfg(""), "A", uri);
    auto* aLc = a->CreateLifecycleService({OperationMode::Autonomous});
    aLc->CreateTimeSyncService()->SetSimulationStepHandler([&](auto, auto) { ++aSteps; }, 1ms);
    auto aFinal = aLc->StartLifecycle();
    std::this_thread::sleep_for(500ms);
    auto p2 = SilKit::CreateParticipant(Cfg(""), "P2", uri);
    auto* p2Lc = p2->CreateLifecycleService({OperationMode::Coordinated});
    p2Lc->CreateTimeSyncService()->SetSimulationStepHandler([&](auto, auto) { ++p2Steps; }, 1ms);
    auto p2Final = p2Lc->StartLifecycle();
    const auto status = cFinal.wait_for(5s);
    std::cout << "steps: C=" << cSteps << " P2=" << p2Steps << " A=" << aSteps << std::endl;
    EXPECT_EQ(status, std::future_status::ready);
    aLc->Stop("cleanup");
    if (status != std::future_status::ready)
        systemController->AbortSimulation();
    cFinal.wait_for(5s);
    p2Final.wait_for(5s);
    aFinal.wait_for(5s);
}

// An autonomous participant without time synchronization (e.g. a bridge or logger) is already running.
// Two coordinated candidates (shared config) start, Zulu slightly before Alpha.
TEST(ITest_ReviewRepro, unsynchronized_observer_aborts_simulation)
{
    auto registry = SilKit::Vendor::Vector::CreateSilKitRegistry(Cfg(""));
    auto uri = registry->StartListening("silkit://localhost:0");
    auto ctrl = SilKit::CreateParticipant(Cfg(""), "Ctrl", uri);
    auto* systemController = SilKit::Experimental::Participant::CreateSystemController(ctrl.get());
    systemController->SetWorkflowConfiguration({{"Alpha", "Zulu"}});

    auto u = SilKit::CreateParticipant(Cfg(R"({"Logging":{"Sinks":[{"Type":"Stdout","Level":"Info"}]}})"), "Observer", uri);
    auto* uLc = u->CreateLifecycleService({OperationMode::Autonomous});
    auto uFinal = uLc->StartLifecycle();
    std::this_thread::sleep_for(300ms);

    const std::string candidate = R"({"Logging":{"Sinks":[{"Type":"Stdout","Level":"Info"}]},"Experimental":{"TimeSynchronization":{"TimeCoordinator":true}}})";
    std::atomic<int> steps{0};
    auto z = SilKit::CreateParticipant(Cfg(candidate), "Zulu", uri);
    auto* zLc = z->CreateLifecycleService({OperationMode::Coordinated});
    zLc->CreateTimeSyncService()->SetSimulationStepHandler([&](auto now, auto) {
        ++steps;
        if (now >= 20ms)
            zLc->Stop("done");
    }, 1ms);
    auto zFinal = zLc->StartLifecycle();
    std::this_thread::sleep_for(300ms);
    auto a = SilKit::CreateParticipant(Cfg(candidate), "Alpha", uri);
    auto* aLc = a->CreateLifecycleService({OperationMode::Coordinated});
    aLc->CreateTimeSyncService()->SetSimulationStepHandler([&](auto, auto) { ++steps; }, 1ms);
    auto aFinal = aLc->StartLifecycle();

    auto st = zFinal.wait_for(5s);
    std::cout << "Zulu lifecycle state: " << to_string(zLc->State()) << ", Alpha: " << to_string(aLc->State()) << ", steps: " << steps << std::endl;
    EXPECT_EQ(st, std::future_status::ready);
    if (st != std::future_status::ready) systemController->AbortSimulation();
    zFinal.wait_for(5s);
    uLc->Stop("cleanup");
    aFinal.wait_for(5s);
    uFinal.wait_for(5s);
}

// Abort from inside the ServicesCreated barrier callback (several autonomous candidates)
TEST(ITest_ReviewRepro, abort_inside_barrier_callback)
{
    auto registry = SilKit::Vendor::Vector::CreateSilKitRegistry(Cfg(""));
    auto uri = registry->StartListening("silkit://localhost:0");
    const std::string candidate = R"({"Logging":{"Sinks":[{"Type":"Stdout","Level":"Info"}]},"Experimental":{"TimeSynchronization":{"TimeCoordinator":true}}})";

    auto a = SilKit::CreateParticipant(Cfg(candidate), "A", uri);
    auto* aLc = a->CreateLifecycleService({OperationMode::Autonomous});
    aLc->CreateTimeSyncService()->SetSimulationStepHandler([](auto, auto) { std::this_thread::sleep_for(1ms); }, 1ms);
    auto aFinal = aLc->StartLifecycle();
    std::this_thread::sleep_for(300ms);

    auto b = SilKit::CreateParticipant(Cfg(candidate), "B", uri);
    auto* bLc = b->CreateLifecycleService({OperationMode::Autonomous});
    bLc->CreateTimeSyncService()->SetSimulationStepHandler([](auto, auto) {}, 1ms);
    auto bFinal = bLc->StartLifecycle();

    auto bs = bFinal.wait_for(3s);
    auto as = aFinal.wait_for(3s);
    std::cout << "A state: " << to_string(aLc->State()) << ", B state: " << to_string(bLc->State()) << std::endl;
    EXPECT_EQ(bs, std::future_status::ready) << "B never reached a final state";
    EXPECT_EQ(as, std::future_status::ready) << "A never reached a final state";
    if (as != std::future_status::ready) aLc->Stop("cleanup");
    if (bs != std::future_status::ready) bLc->Stop("cleanup");
    aFinal.wait_for(3s);
    bFinal.wait_for(3s);
}

} // namespace
