// SPDX-License-Identifier: MIT

#include <memory>
#include <string>

#include "silkit/SilKit.hpp"

#include "config/ConfigurationTestUtils.hpp"
#include "core/internal/IParticipantInternal.hpp"
#include "core/internal/IServiceEndpoint.hpp"
#include "core/vasio/FetchConfigOverride.hpp"
#include "core/vasio/ConfigOverride.hpp"
#include "core/vasio/VAsioRegistry.hpp"
#include "services/logging/QueueingLogger.hpp"
#include "CreateParticipantImpl.hpp"

#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace SilKit {
namespace Core {

namespace {

//! The overlay of participant "P1" in the default simulation, named "" because the registry URI has no path. It sets
//! values in several sections, to show that all of them reach the participant. The connection attempts are read when
//! the participant builds its connection.
constexpr auto kOverrides =R"json({
  "": {
    "P1": {
      "ParticipantName": "OverriddenParticipant",
      "CanControllers": [
        { "Name": "CAN1", "Network": "OverriddenCanNetwork" }
      ],
      "Logging": {
        "Sinks": [
          { "Type": "Stdout", "Level": "Debug" }
        ]
      },
      "Middleware": {
        "ConnectAttempts": 3
      }
    }
  }
})json";

} // namespace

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

    //! The lookup of the registry with the environment variable: an overlay per participant and simulation name.
    static auto Override(const ConfigOverrideRequest& request) -> ConfigOverrideReply
    {
        static const auto overrides = ParseConfigOverrides(kOverrides);
        return MakeConfigOverrideReply(overrides, request);
    }

    auto CreateParticipant(const std::string& name = "P1",
                           std::shared_ptr<SilKit::Config::ParticipantConfiguration> config =
                               SilKit::Config::MakeEmptyParticipantConfigurationImpl())
    {
        return SilKit::CreateParticipantImpl(std::move(config), name, _registryUri);
    }

    template <typename TParticipant>
    static auto Internal(TParticipant& participant) -> IParticipantInternal&
    {
        return dynamic_cast<IParticipantInternal&>(*participant);
    }

    static auto DescriptorOf(SilKit::Services::Can::ICanController* controller) -> const ServiceDescriptor&
    {
        return dynamic_cast<IServiceEndpoint&>(*controller).GetServiceDescriptor();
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

TEST_F(ITest_Internals_ConfigOverride, the_override_is_applied_before_the_participant_is_built)
{
    StartRegistry(Override);

    auto config = SilKit::Config::MakeEmptyParticipantConfigurationImpl();
    config->canControllers.push_back({});
    config->canControllers.back().name = "CAN1";
    config->canControllers.back().network = "Authored";
    config->canControllers.back().useTraceSinks = {"Sink1"};
    config->middleware.tcpQuickAck = true;

    auto participant = CreateParticipant("P1", config);

    const auto& merged = Internal(participant).GetParticipantConfiguration();
    EXPECT_EQ(Internal(participant).GetParticipantName(), "OverriddenParticipant");
    EXPECT_EQ(merged.participantName, "OverriddenParticipant");
    ASSERT_EQ(merged.logging.sinks.size(), 1u);
    EXPECT_EQ(merged.logging.sinks[0].type, SilKit::Config::Sink::Type::Stdout);
    EXPECT_EQ(merged.logging.sinks[0].level, SilKit::Services::Logging::Level::Debug);
    EXPECT_EQ(merged.middleware.connectAttempts, 3);

    // It names the network of the CAN1 entry only. The other fields of the entry and of the middleware stay.
    ASSERT_EQ(merged.canControllers.size(), 1u);
    EXPECT_EQ(merged.canControllers[0].network, "OverriddenCanNetwork");
    EXPECT_THAT(merged.canControllers[0].useTraceSinks, testing::ElementsAre("Sink1"));
    EXPECT_TRUE(merged.middleware.tcpQuickAck);

    EXPECT_EQ(config->participantName, "");
    EXPECT_EQ(config->canControllers[0].network, "Authored");

    // The override wins over the network given in code, and other controllers are not touched. Other participants see
    // the participant under its new name.
    auto* overridden = participant->CreateCanController("CAN1", "RequestedByCode");
    auto* untouched = participant->CreateCanController("CAN2", "RequestedByCode");
    EXPECT_EQ(DescriptorOf(overridden).GetNetworkName(), "OverriddenCanNetwork");
    EXPECT_EQ(DescriptorOf(overridden).GetParticipantName(), "OverriddenParticipant");
    EXPECT_EQ(DescriptorOf(untouched).GetNetworkName(), "RequestedByCode");
}

TEST_F(ITest_Internals_ConfigOverride, an_invalid_overlay_fails_the_creation)
{
    StartRegistry([](const ConfigOverrideRequest&) {
        ConfigOverrideReply reply;
        reply.status = ConfigOverrideReply::Status::Success;
        reply.overlay = R"({"NoSuchSection": 1})";
        return reply;
    });

    EXPECT_THROW(CreateParticipant(), SilKit::ConfigurationError);
}

TEST_F(ITest_Internals_ConfigOverride, a_failed_reply_fails_the_creation_with_the_diagnostic)
{
    StartRegistry([](const ConfigOverrideRequest&) {
        ConfigOverrideReply reply;
        reply.status = ConfigOverrideReply::Status::Failed;
        reply.diagnostic = "not part of the composition";
        return reply;
    });

    EXPECT_THAT([this] { CreateParticipant(); },
                testing::ThrowsMessage<SilKit::SilKitError>(testing::HasSubstr("not part of the composition")));
}

TEST_F(ITest_Internals_ConfigOverride, a_participant_without_an_override_joins_unchanged)
{
    // The overrides name P1 only. P2 gets Success with an empty overlay.
    StartRegistry(Override);

    auto p1 = CreateParticipant("P1");
    auto p2 = CreateParticipant("P2");

    EXPECT_EQ(Internal(p1).GetParticipantName(), "OverriddenParticipant");
    EXPECT_EQ(Internal(p2).GetParticipantName(), "P2");
}

TEST_F(ITest_Internals_ConfigOverride, overrides_are_looked_up_by_participant_name_and_simulation_name)
{
    const auto overrides = ParseConfigOverrides(R"json({
      "Sim1": {
        "ECU_FL": { "CanControllers": [ { "Name": "CAN1", "Network": "CAN_Front" } ] },
        "ECU_FR": { "Middleware": { "ConnectAttempts": 3 } }
      },
      "Sim2": {
        "ECU_FL": { "Middleware": { "ConnectAttempts": 7 } }
      }
    })json");
    ASSERT_EQ(overrides.size(), 3u);

    ConfigOverrideRequest request;
    request.simulationName = "Sim1";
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

    request.simulationName = "Sim2";
    request.participantName = "ECU_FL";
    reply = MakeConfigOverrideReply(overrides, request);
    EXPECT_THAT(reply.overlay, testing::HasSubstr("\"ConnectAttempts\": 7"));
    EXPECT_THAT(reply.overlay, testing::Not(testing::HasSubstr("CAN_Front")));

    request.participantName = "Unknown";
    reply = MakeConfigOverrideReply(overrides, request);
    EXPECT_EQ(reply.status, ConfigOverrideReply::Status::Success);
    EXPECT_TRUE(reply.overlay.empty());

    request.simulationName = "Sim2";
    request.participantName = "ECU_FR";
    reply = MakeConfigOverrideReply(overrides, request);
    EXPECT_EQ(reply.status, ConfigOverrideReply::Status::Success);
    EXPECT_TRUE(reply.overlay.empty());

    request.simulationName = "Unknown";
    request.participantName = "ECU_FL";
    reply = MakeConfigOverrideReply(overrides, request);
    EXPECT_TRUE(reply.overlay.empty());
}

TEST_F(ITest_Internals_ConfigOverride, loading_a_missing_file_is_rejected)
{
    EXPECT_THAT([] { LoadConfigOverrides("/nonexistent/dir/overrides.json"); },
                testing::ThrowsMessage<SilKit::ConfigurationError>(testing::HasSubstr("could not be opened")));
}

TEST_F(ITest_Internals_ConfigOverride, malformed_overrides_are_rejected)
{
    EXPECT_THROW(ParseConfigOverrides("[1, 2]"), SilKit::ConfigurationError);
    EXPECT_THROW(ParseConfigOverrides(R"({"Sim": 5})"), SilKit::ConfigurationError);
    EXPECT_THROW(ParseConfigOverrides(R"({"Sim": {"P1": 5}})"), SilKit::ConfigurationError);
    EXPECT_THROW(ParseConfigOverrides(R"({"Sim": {"P1": {)"), SilKit::ConfigurationError);
}

} // namespace Core
} // namespace SilKit
