// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include <memory>
#include <string>

#include "silkit/SilKit.hpp"

#include "config/ConfigurationTestUtils.hpp"
#include "core/vasio/FetchConfigOverride.hpp"
#include "core/vasio/ConfigOverride.hpp"
#include "core/vasio/VAsioRegistry.hpp"
#include "services/logging/QueueingLogger.hpp"
#include "CreateParticipantImpl.hpp"

#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace SilKit {
namespace Core {

// The fixture is not in an anonymous namespace: VAsioRegistry names it a friend, for SetConfigOverrideLookup.
class ITest_Internals_ConfigOverride : public testing::Test
{
protected:
    //! Without a lookup the registry answers as it does for users: Success with an empty overlay.
    void StartRegistry(VAsioRegistry::ConfigOverrideLookup lookup = {})
    {
        // VAsioRegistry needs the internal configuration type, not the public wrapper.
        _registry = std::make_unique<VAsioRegistry>(SilKit::Config::MakeEmptyParticipantConfigurationImpl());
        if (lookup)
        {
            _registry->SetConfigOverrideLookup(std::move(lookup));
        }
        _registryUri = _registry->StartListening("silkit://localhost:0");
    }

    std::unique_ptr<VAsioRegistry> _registry;
    std::string _registryUri;
};

TEST_F(ITest_Internals_ConfigOverride, a_registry_without_overrides_replies_success_with_an_empty_overlay)
{
    StartRegistry();

    SilKit::Config::ParticipantConfiguration config;
    config.participantName = "P1";
    config.middleware.registryUri = _registryUri;
    SilKit::Services::Logging::QueueingLogger log;

    const auto result = FetchConfigOverride(config, log);

    ASSERT_EQ(result.outcome, ConfigOverrideFetchResult::Outcome::Replied);
    EXPECT_EQ(result.reply.status, ConfigOverrideReply::Status::Success);
    EXPECT_TRUE(result.reply.overlay.empty());
}

TEST_F(ITest_Internals_ConfigOverride, creating_a_participant_without_a_reachable_registry_fails)
{
    auto config = SilKit::Config::MakeEmptyParticipantConfigurationImpl();
    config->middleware.connectAttempts = 1;
    config->middleware.connectTimeoutSeconds = 1.0;
    config->middleware.enableDomainSockets = false;

    // Nothing listens on port 1, so the connection is refused.
    EXPECT_THROW(SilKit::CreateParticipantImpl(config, "P1", "silkit://127.0.0.1:1"), SilKit::SilKitError);
}

TEST_F(ITest_Internals_ConfigOverride, overrides_are_looked_up_by_participant_name)
{
    const auto overrides = ParseConfigOverrides(R"json({
      "ECU_FL": { "CanControllers": [ { "Name": "CAN1", "Network": "CAN_Front" } ] },
      "ECU_FR": { "Middleware": { "ConnectAttempts": 3 } }
    })json");
    ASSERT_EQ(overrides.size(), 2u);

    ConfigOverrideRequest request;
    request.participantName = "ECU_FL";
    auto reply = MakeConfigOverrideReply(overrides, request);
    EXPECT_EQ(reply.status, ConfigOverrideReply::Status::Success);
    EXPECT_THAT(reply.overlay, testing::HasSubstr("CAN_Front"));
    EXPECT_THAT(reply.overlay, testing::Not(testing::HasSubstr("ConnectAttempts")));
    // The overlay is the object itself, without the participant name as its key.
    EXPECT_THAT(reply.overlay, testing::StartsWith("{\"CanControllers\""));
    EXPECT_THAT(reply.overlay, testing::Not(testing::HasSubstr("ECU_FL")));

    request.participantName = "ECU_FR";
    reply = MakeConfigOverrideReply(overrides, request);
    EXPECT_THAT(reply.overlay, testing::HasSubstr("ConnectAttempts"));

    request.participantName = "Unknown";
    reply = MakeConfigOverrideReply(overrides, request);
    EXPECT_EQ(reply.status, ConfigOverrideReply::Status::Success);
    EXPECT_TRUE(reply.overlay.empty());
}

TEST_F(ITest_Internals_ConfigOverride, loading_a_missing_file_is_rejected)
{
    // No file is created: the path does not exist.
    EXPECT_THAT([] { LoadConfigOverrides("/nonexistent/dir/overrides.json"); },
                testing::ThrowsMessage<SilKit::ConfigurationError>(testing::HasSubstr("could not be opened")));
}

TEST_F(ITest_Internals_ConfigOverride, malformed_overrides_are_rejected)
{
    EXPECT_THROW(ParseConfigOverrides("[1, 2]"), SilKit::ConfigurationError);
    EXPECT_THROW(ParseConfigOverrides(R"({"P1": 5})"), SilKit::ConfigurationError);
    EXPECT_THROW(ParseConfigOverrides(R"({"P1": {)"), SilKit::ConfigurationError);
}

} // namespace Core
} // namespace SilKit
