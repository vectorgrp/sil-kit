// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

/*! The DashboardInstance and the logger it gets from the registry.
 *
 *  The registry is destroyed before the dashboard (see SilKitRegistry::RegistryInstance), while the
 *  dashboard's worker thread can still be busy with a request, e.g. to a dashboard that does not
 *  answer. The worker logs through the registry's logger until the dashboard's destructor has
 *  joined it, so the dashboard must keep that logger alive. It used to hold a raw pointer, and the
 *  registry crashed on Windows after Ctrl+C when the dashboard URI was unreachable.
 *
 *  The silent server blocks the worker in its request until the destructor aborts it after the
 *  grace period, so this test takes about five seconds.
 */

#include <atomic>
#include <memory>
#include <string>

#include "gmock/gmock.h"
#include "gtest/gtest.h"

#include "core/vasio/IRegistryEventListener.hpp"
#include "dashboard/CreateDashboardInstance.hpp"
#include "dashboard/IDashboardInstance.hpp"
#include "dashboard/http/FakeHttpServer.hpp"
#include "services/logging/MockLogger.hpp"

namespace {

using testing::_;
using testing::NiceMock;

using SilKit::Services::Logging::MockLogger;
using SilKit::Services::Logging::ILoggerInternal;
using SilKit::Services::Logging::LoggerMessage;
using VSilKit::Tests::FakeHttpServer;
using VSilKit::Tests::Latch;

TEST(Test_DashboardInstance, KeepsTheRegistryLoggerAliveWhileTheWorkerUsesIt)
{
    Latch requestReceived;
    FakeHttpServer server{[&requestReceived](const std::string&) {
        requestReceived.Signal();
        return std::string{}; // go silent
    }};

    std::atomic<bool> registryGone{false};
    std::atomic<int> messagesAfterRegistryGone{0};
    auto logger = std::make_shared<NiceMock<MockLogger>>();
    ON_CALL(*logger, ProcessLoggerMessage(_)).WillByDefault([&](const LoggerMessage&) {
        if (registryGone)
        {
            ++messagesAfterRegistryGone;
        }
    });
    const std::weak_ptr<ILoggerInternal> weakLogger = logger;

    auto dashboard = VSilKit::CreateDashboardInstance("http://127.0.0.1:" + std::to_string(server.Port()));
    auto* listener = dashboard->GetRegistryEventListener();
    listener->OnLoggerCreated(logger);
    listener->OnRegistryUri("silkit://localhost:8500");
    listener->OnParticipantConnected("simulation", "Participant");

    // The worker is now blocked in the request that creates the simulation.
    requestReceived.Wait();

    // The registry goes first and drops its reference to the logger.
    registryGone = true;
    logger.reset();
    EXPECT_FALSE(weakLogger.expired()) << "the dashboard must keep the registry's logger alive";

    // The destructor aborts the blocked request; the worker reports the failure through the logger.
    dashboard.reset();
    EXPECT_GT(messagesAfterRegistryGone.load(), 0) << "the worker logged after the registry was gone";
    EXPECT_TRUE(weakLogger.expired()) << "the dashboard releases the logger when it is destroyed";
}

} // namespace
