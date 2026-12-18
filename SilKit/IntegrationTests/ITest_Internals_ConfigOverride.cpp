// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include <chrono>

#include "silkit/SilKit.hpp"
#include "silkit/vendor/CreateSilKitRegistry.hpp"

#include "config/ConfigurationTestUtils.hpp"
#include "core/vasio/FetchConfigOverride.hpp"
#include "services/logging/QueueingLogger.hpp"
#include "CreateParticipantImpl.hpp"

#include "gtest/gtest.h"

namespace {

using namespace std::chrono_literals;
using namespace SilKit::Core;

class ITest_Internals_ConfigOverride : public testing::Test
{
protected:
    void SetUp() override
    {
        _registry = SilKit::Vendor::Vector::CreateSilKitRegistry(SilKit::Config::MakeEmptyParticipantConfiguration());
        _registryUri = _registry->StartListening("silkit://localhost:0");
    }

    std::unique_ptr<SilKit::Vendor::Vector::ISilKitRegistry> _registry;
    std::string _registryUri;
};

TEST_F(ITest_Internals_ConfigOverride, a_registry_that_does_not_reply_yields_no_override_after_the_timeout)
{
    // The registry does not answer the request yet, like registries without the feature.
    SilKit::Config::ParticipantConfiguration config;
    config.participantName = "P1";
    config.middleware.registryUri = _registryUri;

    SilKit::Services::Logging::QueueingLogger log;

    const auto start = std::chrono::steady_clock::now();
    const auto result = FetchConfigOverride(config, log);
    const auto waited = std::chrono::steady_clock::now() - start;

    EXPECT_EQ(result.outcome, ConfigOverrideFetchResult::Outcome::TimedOut);
    EXPECT_GE(waited, 500ms);
}

TEST_F(ITest_Internals_ConfigOverride, participants_join_after_fetching)
{
    auto&& p1 =
        SilKit::CreateParticipantImpl(SilKit::Config::MakeEmptyParticipantConfigurationImpl(), "P1", _registryUri);
    auto&& p2 =
        SilKit::CreateParticipantImpl(SilKit::Config::MakeEmptyParticipantConfigurationImpl(), "P2", _registryUri);

    EXPECT_NE(p1, nullptr);
    EXPECT_NE(p2, nullptr);
}

TEST_F(ITest_Internals_ConfigOverride, creating_a_participant_without_a_reachable_registry_fails)
{
    auto config = std::make_shared<SilKit::Config::ParticipantConfiguration>();
    config->middleware.connectAttempts = 1;
    config->middleware.connectTimeoutSeconds = 1.0;
    config->middleware.enableDomainSockets = false;

    // Nothing listens on port 1, so the connection is refused.
    EXPECT_THROW(SilKit::CreateParticipantImpl(config, "P1", "silkit://127.0.0.1:1"), SilKit::SilKitError);
}

} // namespace
