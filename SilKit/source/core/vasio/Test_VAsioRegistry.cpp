// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "config/ConfigurationTestUtils.hpp"

#include "util/Uri.hpp"

#include "core/vasio/RegistryEventDump.hpp"
#include "core/vasio/VAsioRegistry.hpp"
#include "core/vasio/io/MakeAsioIoContext.hpp"
#include "core/vasio/mock/FakeVAsioPeer.hpp"

#include <sstream>
#include <utility>
#include <vector>

#include "services/logging/MockLogger.hpp"

#include "gtest/gtest.h"
#include "gmock/gmock.h"


namespace {


TEST(Test_VAsioRegistry, check_start_listening)
{
    using UriType = SilKit::Core::Uri::UriType;

    auto configuration{SilKit::Config::MakeEmptyParticipantConfigurationImpl()};

    {
        SilKit::Core::VAsioRegistry vAsioRegistry{configuration};
        SilKit::Core::Uri registryUri{vAsioRegistry.StartListening("silkit://localhost:0")};
        ASSERT_EQ(registryUri.Type(), UriType::SilKit);
        ASSERT_EQ(registryUri.Host(), "localhost");
        ASSERT_NE(registryUri.Port(), 0);
    }

    {
        SilKit::Core::VAsioRegistry vAsioRegistry{configuration};
        SilKit::Core::Uri registryUri{vAsioRegistry.StartListening("silkit://0.0.0.0:0")};
        ASSERT_EQ(registryUri.Type(), UriType::SilKit);
        ASSERT_EQ(registryUri.Host(), "0.0.0.0");
        ASSERT_NE(registryUri.Port(), 0);
    }

    {
        SilKit::Core::VAsioRegistry vAsioRegistry{configuration};
        SilKit::Core::Uri registryUri{vAsioRegistry.StartListening("silkit://127.0.0.1:0")};
        ASSERT_EQ(registryUri.Type(), UriType::SilKit);
        ASSERT_EQ(registryUri.Host(), "127.0.0.1");
        ASSERT_NE(registryUri.Port(), 0);
    }
}

TEST(Test_VAsioRegistry, start_listening_on_invalid_address_throws)
{
    auto configuration{SilKit::Config::MakeEmptyParticipantConfigurationImpl()};

    SilKit::Core::VAsioRegistry vAsioRegistry{configuration};
    EXPECT_THROW(vAsioRegistry.StartListening("silkit://333.0.0.0:8501"), SilKit::ConfigurationError);
}

auto HasIpV6Loopback() -> bool
{
    ::testing::NiceMock<SilKit::Services::Logging::MockLogger> logger;

    auto ioContext{VSilKit::MakeAsioIoContext({})};
    ioContext->SetLogger(logger);

    try
    {
        ioContext->MakeTcpAcceptor("::1", 0);
        return true;
    }
    catch (const std::exception&)
    {
        return false;
    }
}

TEST(Test_VAsioRegistry, start_listening_on_ipv6_literal_uses_tcp)
{
    if (!HasIpV6Loopback())
    {
        GTEST_SKIP() << "IPv6 loopback is not available";
    }

    auto configuration{SilKit::Config::MakeEmptyParticipantConfigurationImpl()};

    SilKit::Core::VAsioRegistry vAsioRegistry{configuration};
    SilKit::Core::Uri registryUri{vAsioRegistry.StartListening("silkit://[::1]:0")};
    ASSERT_EQ(registryUri.Host(), "[::1]");
    // the port stays 0 if the registry fell back to domain sockets only
    ASSERT_NE(registryUri.Port(), 0);
}


} // namespace

namespace SilKit {
namespace Core {

struct VAsioRegistryTestAccess
{
    static void Announce(VAsioRegistry& registry, IVAsioPeer* peer, const std::string& simulationName,
                         bool supportsRegistrySessions = true)
    {
        ParticipantAnnouncement announcement{};
        announcement.peerInfo = peer->GetInfo();
        announcement.simulationName = simulationName;
        if (supportsRegistrySessions)
        {
            VAsioCapabilities capabilities;
            capabilities.AddCapability(Capabilities::RegistrySessions);
            announcement.peerInfo.capabilities = capabilities.ToCapabilitiesString();
        }
        SerializedMessage message{announcement};
        registry._connection.OnSocketData(peer, message);
    }

    static void Shutdown(VAsioRegistry& registry, IVAsioPeer* peer)
    {
        // The connection calls the registry before it removes the peer. The callback is registered on the io thread of
        // the connection, which does not run in the tests, so it is called here.
        registry.OnPeerShutdown(peer);
        registry._connection.OnPeerShutdown(peer);
    }

    static bool IsPeerRegistered(const VAsioRegistry& registry, const IVAsioPeer* peer)
    {
        return registry._connection.GetPeerRegistration(peer).registered;
    }

    static bool HasPlacement(const VAsioRegistry& registry, const std::string& simulationName)
    {
        return registry.FindPlacement(simulationName) != nullptr;
    }

    static auto UseMockLogger(VAsioRegistry& registry,
                              std::unique_ptr<SilKit::Services::Logging::ILoggerInternal>& originalLogger)
        -> SilKit::Services::Logging::MockLogger&
    {
        auto logger{std::make_unique<testing::NiceMock<SilKit::Services::Logging::MockLogger>>()};
        auto& result{*logger};
        EXPECT_CALL(result, ProcessLoggerMessage(testing::_)).Times(testing::AnyNumber());
        originalLogger = std::move(registry._logger);
        registry._logger = std::move(logger);
        return result;
    }

    static void SendStatus(VAsioRegistry& registry, IVAsioPeer* peer,
                           SilKit::Services::Orchestration::ParticipantState state)
    {
        SilKit::Services::Orchestration::ParticipantStatus status;
        status.participantName = peer->GetInfo().participantName;
        status.state = state;
        registry.ReceiveMsg(peer, status);
    }

    static void SendWorkflowConfiguration(VAsioRegistry& registry, IVAsioPeer* peer,
                                          std::vector<std::string> requiredParticipantNames)
    {
        SilKit::Services::Orchestration::WorkflowConfiguration configuration;
        configuration.requiredParticipantNames = std::move(requiredParticipantNames);
        registry.ReceiveMsg(peer, configuration);
    }
};

} // namespace Core
} // namespace SilKit

namespace {

using SilKit::Core::FakeVAsioPeer;
using SilKit::Core::VAsioRegistry;
using SilKit::Core::VAsioRegistryTestAccess;

class MockRegistryEventListener : public SilKit::Core::IRegistryEventListener
{
public:
    MOCK_METHOD(void, OnLoggerCreated, (SilKit::Services::Logging::ILoggerInternal*), (override));
    MOCK_METHOD(void, OnRegistryUri, (const std::string&), (override));
    MOCK_METHOD(void, OnGenerationCreated, (const std::string&, uint64_t), (override));
    MOCK_METHOD(void, OnGenerationStateChanged,
                (const std::string&, uint64_t, SilKit::Services::Orchestration::SystemState), (override));
    MOCK_METHOD(void, OnGenerationRemoved, (const std::string&, uint64_t), (override));
    MOCK_METHOD(void, OnParticipantConnected, (const std::string&, const std::string&, std::optional<uint64_t>),
                (override));
    MOCK_METHOD(void, OnParticipantDisconnected, (const std::string&, const std::string&, std::optional<uint64_t>),
                (override));
    MOCK_METHOD(void, OnRequiredParticipantsUpdate,
                (const std::string&, const std::string&, SilKit::Util::Span<const std::string>,
                 std::optional<uint64_t>),
                (override));
    MOCK_METHOD(void, OnParticipantStatusUpdate,
                (const std::string&, const std::string&, const SilKit::Services::Orchestration::ParticipantStatus&,
                 std::optional<uint64_t>),
                (override));
    MOCK_METHOD(void, OnServiceDiscoveryEvent,
                (const std::string&, const std::string&, const SilKit::Core::Discovery::ServiceDiscoveryEvent&),
                (override));
    MOCK_METHOD(void, OnMetricsUpdate, (const std::string&, const std::string&, const VSilKit::MetricsUpdate&),
                (override));
};

// The placement of peers into generations is covered by Test_SessionPlacement, these tests cover that the registry
// keeps a placement per simulation name and reads the registered peers from the connection.
class Test_VAsioRegistrySimulations : public testing::Test
{
protected:
    Test_VAsioRegistrySimulations()
        : _registry{SilKit::Config::MakeEmptyParticipantConfigurationImpl(), &_listener}
    {
    }

    std::unique_ptr<SilKit::Services::Logging::ILoggerInternal> _originalLogger;
    testing::NiceMock<MockRegistryEventListener> _listener;
    VAsioRegistry _registry;
};

constexpr char SessionSimName[]{".well-known/sil-kit/sessions/Sim"};

TEST_F(Test_VAsioRegistrySimulations, session_rejects_legacy_participant_with_local_acceptor_before_admission)
{
    using namespace SilKit::Core;

    FakeVAsioPeer peer{"A", SessionSimName};
    peer._peerInfo.acceptorUris.insert(peer._peerInfo.acceptorUris.begin(), "local:///tmp/A1234.silkit");
    EXPECT_CALL(_listener, OnParticipantConnected(testing::_, testing::_, testing::_)).Times(0);
    EXPECT_CALL(peer, SendSilKitMsg(testing::An<SerializedMessage>())).WillOnce([](SerializedMessage message) {
        ASSERT_EQ(message.GetRegistryKind(), RegistryMessageKind::ParticipantAnnouncementReply);
        const auto reply{message.Deserialize<ParticipantAnnouncementReply>()};
        EXPECT_EQ(reply.status, ParticipantAnnouncementReply::Status::Failed);
        EXPECT_THAT(reply.diagnostic,
                    testing::HasSubstr(std::string{"'"} + SessionSimName + "' requires registry-sessions support"));
        EXPECT_THAT(reply.diagnostic, testing::HasSubstr("participant 'A'"));
    });

    VAsioRegistryTestAccess::Announce(_registry, &peer, SessionSimName, false);
    EXPECT_FALSE(VAsioRegistryTestAccess::HasPlacement(_registry, SessionSimName));
    EXPECT_FALSE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, &peer));
}

TEST_F(Test_VAsioRegistrySimulations, session_admits_legacy_participant_without_local_acceptor)
{
    using namespace SilKit::Core;

    // The default FakeVAsioPeer only announces a TCP acceptor.
    FakeVAsioPeer peer{"A", SessionSimName};
    EXPECT_CALL(_listener, OnGenerationCreated(SessionSimName, 1));
    EXPECT_CALL(_listener, OnParticipantConnected(SessionSimName, "A", std::optional<uint64_t>{1}));
    EXPECT_CALL(peer, SendSilKitMsg(testing::An<SerializedMessage>()))
        .WillOnce([](SerializedMessage message) {
        EXPECT_EQ(message.GetRegistryKind(), RegistryMessageKind::KnownParticipants);
    }).WillOnce([](SerializedMessage message) {
        ASSERT_EQ(message.GetRegistryKind(), RegistryMessageKind::ParticipantAnnouncementReply);
        const auto reply{message.Deserialize<ParticipantAnnouncementReply>()};
        EXPECT_EQ(reply.status, ParticipantAnnouncementReply::Status::Success);
    });

    VAsioRegistryTestAccess::Announce(_registry, &peer, SessionSimName, false);
    EXPECT_TRUE(VAsioRegistryTestAccess::HasPlacement(_registry, SessionSimName));
    EXPECT_TRUE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, &peer));
}

TEST_F(Test_VAsioRegistrySimulations, session_places_legacy_and_current_participants_into_separate_generations)
{
    FakeVAsioPeer legacy{"A", SessionSimName};
    FakeVAsioPeer current{"A", SessionSimName};
    testing::InSequence sequence;
    EXPECT_CALL(_listener, OnGenerationCreated(SessionSimName, 1));
    EXPECT_CALL(_listener, OnParticipantConnected(SessionSimName, "A", std::optional<uint64_t>{1}));
    EXPECT_CALL(_listener, OnGenerationCreated(SessionSimName, 2));
    EXPECT_CALL(_listener, OnParticipantConnected(SessionSimName, "A", std::optional<uint64_t>{2}));

    VAsioRegistryTestAccess::Announce(_registry, &legacy, SessionSimName, false);
    VAsioRegistryTestAccess::Announce(_registry, &current, SessionSimName);
}

TEST_F(Test_VAsioRegistrySimulations, registry_confirms_session_support_only_for_session_joins)
{
    using namespace SilKit::Core;

    FakeVAsioPeer sessionPeer{"A", SessionSimName};
    FakeVAsioPeer legacyPeer{"A", "Sim"};
    const auto expectSuccessfulJoin = [](FakeVAsioPeer& peer, bool expectConfirmation) {
        EXPECT_CALL(peer, SendSilKitMsg(testing::An<SerializedMessage>()))
            .WillOnce([](SerializedMessage message) {
            EXPECT_EQ(message.GetRegistryKind(), RegistryMessageKind::KnownParticipants);
        }).WillOnce([expectConfirmation](SerializedMessage message) {
            ASSERT_EQ(message.GetRegistryKind(), RegistryMessageKind::ParticipantAnnouncementReply);
            const auto reply{message.Deserialize<ParticipantAnnouncementReply>()};
            EXPECT_EQ(reply.status, ParticipantAnnouncementReply::Status::Success);
            EXPECT_EQ(VAsioCapabilities{reply.confirmedCapability}.HasCapability(Capabilities::RegistrySessions),
                      expectConfirmation);
        });
    };
    expectSuccessfulJoin(sessionPeer, true);
    expectSuccessfulJoin(legacyPeer, false);

    VAsioRegistryTestAccess::Announce(_registry, &sessionPeer, SessionSimName);
    VAsioRegistryTestAccess::Announce(_registry, &legacyPeer, "Sim", false);
}

TEST_F(Test_VAsioRegistrySimulations, generation_creation_notifies_before_connection_and_not_for_lazy_lifecycle_state)
{
    FakeVAsioPeer a1{"A", SessionSimName};
    FakeVAsioPeer b{"B", SessionSimName};
    FakeVAsioPeer a2{"A", SessionSimName};
    testing::InSequence sequence;
    EXPECT_CALL(_listener, OnGenerationCreated(SessionSimName, 1));
    EXPECT_CALL(_listener, OnParticipantConnected(SessionSimName, "A", std::optional<uint64_t>{1}));
    EXPECT_CALL(_listener, OnParticipantConnected(SessionSimName, "B", std::optional<uint64_t>{1}));
    EXPECT_CALL(_listener, OnGenerationCreated(SessionSimName, 2));
    EXPECT_CALL(_listener, OnParticipantConnected(SessionSimName, "A", std::optional<uint64_t>{2}));

    VAsioRegistryTestAccess::Announce(_registry, &a1, SessionSimName);
    VAsioRegistryTestAccess::Announce(_registry, &b, SessionSimName);
    VAsioRegistryTestAccess::SendStatus(_registry, &a1,
                                        SilKit::Services::Orchestration::ParticipantState::ServicesCreated);
    VAsioRegistryTestAccess::SendWorkflowConfiguration(_registry, &b, {"A", "B"});
    VAsioRegistryTestAccess::SendWorkflowConfiguration(_registry, &b, {"B", "A"});
    VAsioRegistryTestAccess::Announce(_registry, &a2, SessionSimName);
}

TEST(Test_VAsioRegistryEventDump, dumps_the_generation_lifecycle_of_a_session_simulation)
{
    std::ostringstream out;
    SilKit::Core::RegistryEventDump dump{out, nullptr};
    VAsioRegistry registry{SilKit::Config::MakeEmptyParticipantConfigurationImpl(), &dump};
    FakeVAsioPeer a{"A", SessionSimName};

    VAsioRegistryTestAccess::Announce(registry, &a, SessionSimName);
    VAsioRegistryTestAccess::SendWorkflowConfiguration(registry, &a, {"A"});
    VAsioRegistryTestAccess::SendStatus(registry, &a, SilKit::Services::Orchestration::ParticipantState::Running);
    VAsioRegistryTestAccess::Shutdown(registry, &a);

    const auto text = out.str();
    const auto position = [&](const std::string& needle) { return text.find(needle); };
    const auto sim = std::string{R"("simulation":")"} + SessionSimName + '"';
    const auto created = position(R"("type":"generation_created",)" + sim + R"(,"generation":1})");
    const auto connected = position(R"("type":"participant_connected",)" + sim + R"(,"name":"A","generation":1})");
    const auto required = position(R"("type":"required_participants")");
    const auto status = position(R"("type":"participant_status")");
    const auto disconnected = position(R"("type":"participant_disconnected")");
    const auto removed = position(R"("type":"generation_removed",)" + sim + R"(,"generation":1})");
    for (const auto found : {created, connected, required, status, disconnected, removed})
    {
        ASSERT_NE(found, std::string::npos) << text;
    }
    EXPECT_LT(created, connected);
    EXPECT_LT(connected, disconnected);
    EXPECT_LT(disconnected, removed);
}

TEST_F(Test_VAsioRegistrySimulations, generation_numbering_is_per_simulation_and_resets_only_after_all_peers_leave)
{
    FakeVAsioPeer a1{"A", ".well-known/sil-kit/sessions/Sim1"};
    FakeVAsioPeer a2{"A", ".well-known/sil-kit/sessions/Sim1"};
    FakeVAsioPeer other{"A", ".well-known/sil-kit/sessions/Sim2"};
    testing::InSequence sequence;
    EXPECT_CALL(_listener, OnGenerationCreated(".well-known/sil-kit/sessions/Sim1", 1));
    EXPECT_CALL(_listener, OnGenerationCreated(".well-known/sil-kit/sessions/Sim2", 1));
    EXPECT_CALL(_listener, OnGenerationCreated(".well-known/sil-kit/sessions/Sim1", 2));
    EXPECT_CALL(_listener, OnGenerationRemoved(".well-known/sil-kit/sessions/Sim1", 2));
    EXPECT_CALL(_listener, OnGenerationCreated(".well-known/sil-kit/sessions/Sim1", 3));
    EXPECT_CALL(_listener, OnGenerationRemoved(".well-known/sil-kit/sessions/Sim1", 1));
    EXPECT_CALL(_listener, OnGenerationRemoved(".well-known/sil-kit/sessions/Sim1", 3));
    EXPECT_CALL(_listener, OnGenerationCreated(".well-known/sil-kit/sessions/Sim1", 1));

    VAsioRegistryTestAccess::Announce(_registry, &a1, ".well-known/sil-kit/sessions/Sim1");
    VAsioRegistryTestAccess::Announce(_registry, &other, ".well-known/sil-kit/sessions/Sim2");
    VAsioRegistryTestAccess::Announce(_registry, &a2, ".well-known/sil-kit/sessions/Sim1");
    VAsioRegistryTestAccess::Shutdown(_registry, &a2);
    VAsioRegistryTestAccess::Announce(_registry, &a2, ".well-known/sil-kit/sessions/Sim1");
    VAsioRegistryTestAccess::Shutdown(_registry, &a1);
    VAsioRegistryTestAccess::Shutdown(_registry, &a2);
    VAsioRegistryTestAccess::Announce(_registry, &a1, ".well-known/sil-kit/sessions/Sim1");
}

TEST_F(Test_VAsioRegistrySimulations, generation_state_changes_are_aggregate_per_generation_and_continue_after_start)
{
    using ParticipantState = SilKit::Services::Orchestration::ParticipantState;
    using SystemState = SilKit::Services::Orchestration::SystemState;

    FakeVAsioPeer a1{"A", SessionSimName};
    FakeVAsioPeer b1{"B", SessionSimName};
    FakeVAsioPeer controller1{"Controller", SessionSimName};
    FakeVAsioPeer a2{"A", SessionSimName};
    FakeVAsioPeer b2{"B", SessionSimName};
    FakeVAsioPeer controller2{"Controller", SessionSimName};
    for (auto* peer : {&a1, &b1, &controller1, &a2, &b2, &controller2})
    {
        VAsioRegistryTestAccess::Announce(_registry, peer, SessionSimName);
    }
    for (auto* controller : {&controller1, &controller2})
    {
        VAsioRegistryTestAccess::SendWorkflowConfiguration(_registry, controller, {"A", "B"});
    }

    const std::vector<std::pair<ParticipantState, SystemState>> states{
        {ParticipantState::ServicesCreated, SystemState::ServicesCreated},
        {ParticipantState::CommunicationInitializing, SystemState::CommunicationInitializing},
        {ParticipantState::CommunicationInitialized, SystemState::CommunicationInitialized},
        {ParticipantState::ReadyToRun, SystemState::ReadyToRun},
        {ParticipantState::Running, SystemState::Running},
        {ParticipantState::Stopping, SystemState::Stopping},
        {ParticipantState::Stopped, SystemState::Stopped},
        {ParticipantState::ShuttingDown, SystemState::ShuttingDown},
        {ParticipantState::Shutdown, SystemState::Shutdown},
    };
    testing::InSequence sequence;
    for (const auto& statesAtStep : states)
    {
        EXPECT_CALL(_listener, OnGenerationStateChanged(SessionSimName, 1, statesAtStep.second));
        EXPECT_CALL(_listener, OnGenerationStateChanged(SessionSimName, 2, statesAtStep.second));
    }
    for (const auto& statesAtStep : states)
    {
        for (auto* peer : {&a1, &a2, &b1, &b2})
        {
            VAsioRegistryTestAccess::SendStatus(_registry, peer, statesAtStep.first);
            VAsioRegistryTestAccess::SendStatus(_registry, peer, statesAtStep.first);
        }
    }
}

TEST_F(Test_VAsioRegistrySimulations,
       generation_state_changes_on_accepted_workflow_but_not_repeated_or_rejected_workflows)
{
    using ParticipantState = SilKit::Services::Orchestration::ParticipantState;
    using SystemState = SilKit::Services::Orchestration::SystemState;

    FakeVAsioPeer a{"A", SessionSimName};
    FakeVAsioPeer controller{"Controller", SessionSimName};
    VAsioRegistryTestAccess::Announce(_registry, &a, SessionSimName);
    VAsioRegistryTestAccess::Announce(_registry, &controller, SessionSimName);

    EXPECT_CALL(_listener, OnGenerationStateChanged(testing::_, testing::_, testing::_)).Times(0);
    for (const auto state :
         {ParticipantState::ServicesCreated, ParticipantState::CommunicationInitializing,
          ParticipantState::CommunicationInitialized, ParticipantState::ReadyToRun, ParticipantState::Running})
    {
        VAsioRegistryTestAccess::SendStatus(_registry, &a, state);
    }
    testing::Mock::VerifyAndClearExpectations(&_listener);

    EXPECT_CALL(_listener, OnGenerationStateChanged(SessionSimName, 1, SystemState::Running)).Times(1);
    VAsioRegistryTestAccess::SendWorkflowConfiguration(_registry, &controller, {"A"});
    VAsioRegistryTestAccess::SendWorkflowConfiguration(_registry, &controller, {"A"});
    VAsioRegistryTestAccess::SendWorkflowConfiguration(_registry, &controller, {"B"});
}

TEST_F(Test_VAsioRegistrySimulations, generation_departures_report_state_changes_and_remove_only_after_last_peer)
{
    using ParticipantState = SilKit::Services::Orchestration::ParticipantState;
    using SystemState = SilKit::Services::Orchestration::SystemState;

    FakeVAsioPeer a{"A", SessionSimName};
    FakeVAsioPeer controller{"Controller", SessionSimName};
    VAsioRegistryTestAccess::Announce(_registry, &a, SessionSimName);
    VAsioRegistryTestAccess::Announce(_registry, &controller, SessionSimName);
    VAsioRegistryTestAccess::SendWorkflowConfiguration(_registry, &controller, {"A"});
    for (const auto state :
         {ParticipantState::ServicesCreated, ParticipantState::CommunicationInitializing,
          ParticipantState::CommunicationInitialized, ParticipantState::ReadyToRun, ParticipantState::Running})
    {
        VAsioRegistryTestAccess::SendStatus(_registry, &a, state);
    }

    EXPECT_CALL(_listener, OnGenerationStateChanged(testing::_, testing::_, testing::_)).Times(0);
    testing::InSequence sequence;
    EXPECT_CALL(_listener, OnParticipantDisconnected(SessionSimName, "A", std::optional<uint64_t>{1}));
    EXPECT_CALL(_listener, OnGenerationStateChanged(SessionSimName, 1, SystemState::Invalid));
    EXPECT_CALL(_listener, OnParticipantDisconnected(SessionSimName, "Controller", std::optional<uint64_t>{1}));
    EXPECT_CALL(_listener, OnGenerationRemoved(SessionSimName, 1));

    VAsioRegistryTestAccess::Shutdown(_registry, &a);
    VAsioRegistryTestAccess::Shutdown(_registry, &a);
    VAsioRegistryTestAccess::Shutdown(_registry, &controller);
}

TEST_F(Test_VAsioRegistrySimulations, participant_events_keep_the_sending_peers_generation_when_names_overlap)
{
    using ParticipantState = SilKit::Services::Orchestration::ParticipantState;
    FakeVAsioPeer a1{"A", SessionSimName};
    FakeVAsioPeer a2{"A", SessionSimName};
    testing::InSequence sequence;
    EXPECT_CALL(_listener, OnParticipantConnected(SessionSimName, "A", std::optional<uint64_t>{1}));
    EXPECT_CALL(_listener, OnParticipantConnected(SessionSimName, "A", std::optional<uint64_t>{2}));
    EXPECT_CALL(_listener, OnParticipantStatusUpdate(SessionSimName, "A", testing::_, std::optional<uint64_t>{2}));
    EXPECT_CALL(_listener, OnParticipantStatusUpdate(SessionSimName, "A", testing::_, std::optional<uint64_t>{1}));
    EXPECT_CALL(_listener, OnRequiredParticipantsUpdate(SessionSimName, "A", testing::_, std::optional<uint64_t>{1}));
    EXPECT_CALL(_listener, OnRequiredParticipantsUpdate(SessionSimName, "A", testing::_, std::optional<uint64_t>{2}));
    EXPECT_CALL(_listener, OnParticipantDisconnected(SessionSimName, "A", std::optional<uint64_t>{1}));
    EXPECT_CALL(_listener, OnParticipantStatusUpdate(SessionSimName, "A", testing::_, std::optional<uint64_t>{2}));
    EXPECT_CALL(_listener, OnParticipantDisconnected(SessionSimName, "A", std::optional<uint64_t>{2}));

    VAsioRegistryTestAccess::Announce(_registry, &a1, SessionSimName);
    VAsioRegistryTestAccess::Announce(_registry, &a2, SessionSimName);
    VAsioRegistryTestAccess::SendStatus(_registry, &a2, ParticipantState::ServicesCreated);
    VAsioRegistryTestAccess::SendStatus(_registry, &a1, ParticipantState::ServicesCreated);
    VAsioRegistryTestAccess::SendWorkflowConfiguration(_registry, &a1, {"A"});
    VAsioRegistryTestAccess::SendWorkflowConfiguration(_registry, &a2, {"A"});
    VAsioRegistryTestAccess::Shutdown(_registry, &a1);
    VAsioRegistryTestAccess::SendStatus(_registry, &a2, ParticipantState::CommunicationInitializing);
    VAsioRegistryTestAccess::Shutdown(_registry, &a2);
}

TEST_F(Test_VAsioRegistrySimulations, legacy_simulations_do_not_notify_generation_events)
{
    EXPECT_CALL(_listener, OnGenerationCreated(testing::_, testing::_)).Times(0);
    EXPECT_CALL(_listener, OnGenerationStateChanged(testing::_, testing::_, testing::_)).Times(0);
    EXPECT_CALL(_listener, OnGenerationRemoved(testing::_, testing::_)).Times(0);
    for (const auto& simulationName : {"", "Sim", "session", "Session/x"})
    {
        FakeVAsioPeer peer{"A", simulationName};
        EXPECT_CALL(_listener, OnParticipantConnected(simulationName, "A", std::optional<uint64_t>{}));
        EXPECT_CALL(_listener, OnParticipantDisconnected(simulationName, "A", std::optional<uint64_t>{}));
        EXPECT_CALL(_listener, OnParticipantStatusUpdate(simulationName, "A", testing::_, std::optional<uint64_t>{}));
        EXPECT_CALL(_listener,
                    OnRequiredParticipantsUpdate(simulationName, "A", testing::_, std::optional<uint64_t>{}));
        VAsioRegistryTestAccess::Announce(_registry, &peer, simulationName);
        VAsioRegistryTestAccess::SendWorkflowConfiguration(_registry, &peer, {"A"});
        VAsioRegistryTestAccess::SendStatus(_registry, &peer,
                                            SilKit::Services::Orchestration::ParticipantState::ServicesCreated);
        VAsioRegistryTestAccess::Shutdown(_registry, &peer);
    }
}

TEST_F(Test_VAsioRegistrySimulations, announcing_a_peer_sends_the_known_participants_and_registers_it)
{
    FakeVAsioPeer a{"A", "Sim"};
    FakeVAsioPeer b{"B", "Sim"};

    // the known participants and the announcement reply
    EXPECT_CALL(a, SendSilKitMsg(testing::An<SilKit::Core::SerializedMessage>())).Times(2);
    EXPECT_CALL(b, SendSilKitMsg(testing::An<SilKit::Core::SerializedMessage>())).Times(2);

    VAsioRegistryTestAccess::Announce(_registry, &a, "Sim");
    VAsioRegistryTestAccess::Announce(_registry, &b, "Sim");

    EXPECT_TRUE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, &a));
    EXPECT_TRUE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, &b));
}

TEST_F(Test_VAsioRegistrySimulations, peers_with_the_same_name_are_placed_into_different_generations)
{
    FakeVAsioPeer a1{"A", SessionSimName};
    FakeVAsioPeer a2{"A", SessionSimName};

    VAsioRegistryTestAccess::Announce(_registry, &a1, SessionSimName);
    VAsioRegistryTestAccess::Announce(_registry, &a2, SessionSimName);

    EXPECT_EQ(a1.GetServiceDescriptor().GetGeneration(), 1u);
    EXPECT_EQ(a2.GetServiceDescriptor().GetGeneration(), 2u);
    EXPECT_TRUE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, &a1));
    EXPECT_TRUE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, &a2));
}

TEST_F(Test_VAsioRegistrySimulations, participant_with_same_name_but_different_simulation_name_gets_its_own_generation)
{
    FakeVAsioPeer a1{"A", ".well-known/sil-kit/sessions/Sim1"};
    FakeVAsioPeer a2{"A", ".well-known/sil-kit/sessions/Sim2"};

    VAsioRegistryTestAccess::Announce(_registry, &a1, ".well-known/sil-kit/sessions/Sim1");
    EXPECT_EQ(a1.GetServiceDescriptor().GetGeneration(), 1u);

    VAsioRegistryTestAccess::Announce(_registry, &a2, ".well-known/sil-kit/sessions/Sim2");
    EXPECT_EQ(a2.GetServiceDescriptor().GetGeneration(), 1u);

    VAsioRegistryTestAccess::Shutdown(_registry, &a1);
    EXPECT_FALSE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, &a1));
    EXPECT_TRUE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, &a2));

    VAsioRegistryTestAccess::Announce(_registry, &a1, ".well-known/sil-kit/sessions/Sim1");
    EXPECT_EQ(a1.GetServiceDescriptor().GetGeneration(), 1u);
}

TEST_F(Test_VAsioRegistrySimulations, status_and_workflow_configuration_reach_the_placement_of_the_sender)
{
    using ParticipantState = SilKit::Services::Orchestration::ParticipantState;

    FakeVAsioPeer a{"A", SessionSimName};
    FakeVAsioPeer b{"B", SessionSimName};
    FakeVAsioPeer controller{"Controller", SessionSimName};

    VAsioRegistryTestAccess::Announce(_registry, &a, SessionSimName);
    VAsioRegistryTestAccess::Announce(_registry, &b, SessionSimName);
    VAsioRegistryTestAccess::Announce(_registry, &controller, SessionSimName);

    VAsioRegistryTestAccess::SendWorkflowConfiguration(_registry, &controller, {"A", "B"});
    for (auto* peer : {&a, &b})
    {
        for (const auto state : {ParticipantState::ServicesCreated, ParticipantState::CommunicationInitializing,
                                 ParticipantState::CommunicationInitialized, ParticipantState::ReadyToRun})
        {
            VAsioRegistryTestAccess::SendStatus(_registry, peer, state);
        }
    }

    // the simulation has started, so the coordinated participant is placed into a new generation when it rejoins
    VAsioRegistryTestAccess::Shutdown(_registry, &a);
    VAsioRegistryTestAccess::Announce(_registry, &a, SessionSimName);
    EXPECT_EQ(a.GetServiceDescriptor().GetGeneration(), 2u);
}

TEST_F(Test_VAsioRegistrySimulations, multiple_running_generations_coexist_and_are_removed_after_shutdown)
{
    using ParticipantState = SilKit::Services::Orchestration::ParticipantState;
    using SilKit::Services::Logging::ALoggerMessageWith;
    using SilKit::Services::Logging::Level;

    auto& logger{VAsioRegistryTestAccess::UseMockLogger(_registry, _originalLogger)};
    for (const auto* message : {"The simulation '.well-known/sil-kit/sessions/Sim' in generation 1 has started",
                                "The simulation '.well-known/sil-kit/sessions/Sim' in generation 2 has started"})
    {
        EXPECT_CALL(logger, ProcessLoggerMessage(ALoggerMessageWith(Level::Info, message))).Times(1);
    }
    int disconnectedCalls{0};
    _registry.SetAllDisconnectedHandler([&disconnectedCalls] { ++disconnectedCalls; });
    FakeVAsioPeer a1{"A", SessionSimName};
    FakeVAsioPeer a2{"A", SessionSimName};
    FakeVAsioPeer b1{"B", SessionSimName};
    FakeVAsioPeer b2{"B", SessionSimName};
    FakeVAsioPeer controller1{"Controller", SessionSimName};
    FakeVAsioPeer controller2{"Controller", SessionSimName};

    for (auto* peer : {&a1, &b1, &controller1, &a2, &b2, &controller2})
    {
        VAsioRegistryTestAccess::Announce(_registry, peer, SessionSimName);
        ASSERT_TRUE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, peer));
    }
    for (auto* peer : {&a1, &b1, &controller1})
    {
        EXPECT_EQ(peer->GetServiceDescriptor().GetGeneration(), 1u);
    }
    for (auto* peer : {&a2, &b2, &controller2})
    {
        EXPECT_EQ(peer->GetServiceDescriptor().GetGeneration(), 2u);
    }

    for (auto* controller : {&controller1, &controller2})
    {
        VAsioRegistryTestAccess::SendWorkflowConfiguration(_registry, controller, {"A", "B"});
    }
    for (const auto state :
         {ParticipantState::ServicesCreated, ParticipantState::CommunicationInitializing,
          ParticipantState::CommunicationInitialized, ParticipantState::ReadyToRun, ParticipantState::Running})
    {
        for (auto* peer : {&a1, &b1, &a2, &b2})
        {
            VAsioRegistryTestAccess::SendStatus(_registry, peer, state);
        }
    }
    testing::Mock::VerifyAndClearExpectations(&logger);

    for (auto* peer : {&a1, &b1, &controller1})
    {
        VAsioRegistryTestAccess::Shutdown(_registry, peer);
        EXPECT_FALSE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, peer));
        EXPECT_EQ(disconnectedCalls, 0);
    }
    EXPECT_TRUE(VAsioRegistryTestAccess::HasPlacement(_registry, SessionSimName));
    for (auto* peer : {&a2, &b2, &controller2})
    {
        EXPECT_TRUE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, peer));
    }

    for (auto* peer : {&a2, &b2})
    {
        VAsioRegistryTestAccess::Shutdown(_registry, peer);
        EXPECT_FALSE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, peer));
        EXPECT_EQ(disconnectedCalls, 0);
        EXPECT_TRUE(VAsioRegistryTestAccess::HasPlacement(_registry, SessionSimName));
    }
    VAsioRegistryTestAccess::Shutdown(_registry, &controller2);
    EXPECT_FALSE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, &controller2));
    EXPECT_FALSE(VAsioRegistryTestAccess::HasPlacement(_registry, SessionSimName));
    EXPECT_EQ(disconnectedCalls, 1);

    VAsioRegistryTestAccess::Announce(_registry, &a1, SessionSimName);
    EXPECT_EQ(a1.GetServiceDescriptor().GetGeneration(), 1u);
    VAsioRegistryTestAccess::Shutdown(_registry, &a1);
}

TEST_F(Test_VAsioRegistrySimulations, workflow_contract_survives_generation_removal_and_resets_with_simulation)
{
    using SilKit::Services::Logging::ALoggerMessageWith;
    using SilKit::Services::Logging::Level;

    auto& logger{VAsioRegistryTestAccess::UseMockLogger(_registry, _originalLogger)};
    FakeVAsioPeer controller1{"Controller", SessionSimName};
    FakeVAsioPeer controller2{"Controller", SessionSimName};
    FakeVAsioPeer otherController{"OtherController", SessionSimName};
    VAsioRegistryTestAccess::Announce(_registry, &controller1, SessionSimName);
    VAsioRegistryTestAccess::Announce(_registry, &controller2, SessionSimName);
    VAsioRegistryTestAccess::SendWorkflowConfiguration(_registry, &controller1, {"A", "B"});
    VAsioRegistryTestAccess::Shutdown(_registry, &controller1);
    ASSERT_TRUE(VAsioRegistryTestAccess::HasPlacement(_registry, SessionSimName));

    // Removing the original generation must not allow a different required-name set.
    EXPECT_CALL(logger, ProcessLoggerMessage(ALoggerMessageWith(Level::Error))).Times(1);
    VAsioRegistryTestAccess::SendWorkflowConfiguration(_registry, &controller2, {"A"});
    testing::Mock::VerifyAndClearExpectations(&logger);
    EXPECT_CALL(logger, ProcessLoggerMessage(testing::_)).Times(testing::AnyNumber());
    // Reordered names are equivalent. Keep this expectation through the fresh simulation below.
    EXPECT_CALL(logger, ProcessLoggerMessage(ALoggerMessageWith(Level::Error))).Times(0);
    VAsioRegistryTestAccess::SendWorkflowConfiguration(_registry, &controller2, {"B", "A"});
    VAsioRegistryTestAccess::Shutdown(_registry, &controller2);
    ASSERT_FALSE(VAsioRegistryTestAccess::HasPlacement(_registry, SessionSimName));

    // With no peers left, both the generation counter and workflow contract reset.
    VAsioRegistryTestAccess::Announce(_registry, &otherController, SessionSimName);
    EXPECT_EQ(otherController.GetServiceDescriptor().GetGeneration(), 1u);
    VAsioRegistryTestAccess::SendWorkflowConfiguration(_registry, &otherController, {"C"});
    VAsioRegistryTestAccess::Shutdown(_registry, &otherController);
}

TEST_F(Test_VAsioRegistrySimulations, state_of_a_generation_is_dropped_when_its_last_peer_shuts_down)
{
    using ParticipantState = SilKit::Services::Orchestration::ParticipantState;

    FakeVAsioPeer a1{"A", SessionSimName};
    FakeVAsioPeer b1{"B", SessionSimName};
    FakeVAsioPeer a2{"A", SessionSimName};
    FakeVAsioPeer b2{"B", SessionSimName};
    FakeVAsioPeer controller1{"Controller", SessionSimName};
    FakeVAsioPeer controller2{"Controller", SessionSimName};

    // Generation 1 keeps the placement of the simulation alive.
    VAsioRegistryTestAccess::Announce(_registry, &a1, SessionSimName);
    VAsioRegistryTestAccess::Announce(_registry, &b1, SessionSimName);

    VAsioRegistryTestAccess::Announce(_registry, &a2, SessionSimName);
    VAsioRegistryTestAccess::Announce(_registry, &b2, SessionSimName);
    VAsioRegistryTestAccess::Announce(_registry, &controller2, SessionSimName);
    ASSERT_EQ(b2.GetServiceDescriptor().GetGeneration(), 2u);
    VAsioRegistryTestAccess::SendWorkflowConfiguration(_registry, &controller2, {"A", "B"});
    for (auto* peer : {&a2, &b2})
    {
        for (const auto state : {ParticipantState::ServicesCreated, ParticipantState::CommunicationInitializing,
                                 ParticipantState::CommunicationInitialized, ParticipantState::ReadyToRun})
        {
            VAsioRegistryTestAccess::SendStatus(_registry, peer, state);
        }
    }

    VAsioRegistryTestAccess::Shutdown(_registry, &a2);
    VAsioRegistryTestAccess::Shutdown(_registry, &b2);
    VAsioRegistryTestAccess::Shutdown(_registry, &controller2);

    // A fresh generation can admit both required participants without inheriting started state.
    VAsioRegistryTestAccess::Announce(_registry, &a2, SessionSimName);
    EXPECT_EQ(a2.GetServiceDescriptor().GetGeneration(), 3u);
    VAsioRegistryTestAccess::Announce(_registry, &b2, SessionSimName);
    EXPECT_EQ(b2.GetServiceDescriptor().GetGeneration(), 3u);
}

TEST_F(Test_VAsioRegistrySimulations, repeated_shutdown_does_not_remove_a_peer_that_took_the_name_over)
{
    using SilKit::Services::Logging::ALoggerMessageWith;
    using SilKit::Services::Logging::Level;

    auto& logger{VAsioRegistryTestAccess::UseMockLogger(_registry, _originalLogger)};
    EXPECT_CALL(logger, ProcessLoggerMessage(ALoggerMessageWith(
                            Level::Debug, "Duplicate peer 'A' has shut down, which had no participant information")))
        .Times(2);
    for (const auto& simulationName : {"Sim", ".well-known/sil-kit/sessions/x"})
    {
        FakeVAsioPeer a{"A", simulationName};
        FakeVAsioPeer b{"B", simulationName};
        FakeVAsioPeer aRejoined{"A", simulationName};

        VAsioRegistryTestAccess::Announce(_registry, &a, simulationName);
        VAsioRegistryTestAccess::Announce(_registry, &b, simulationName);
        VAsioRegistryTestAccess::Shutdown(_registry, &a);

        VAsioRegistryTestAccess::Announce(_registry, &aRejoined, simulationName);
        ASSERT_TRUE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, &aRejoined));

        // The stale peer still carries the generation in session mode, but is no longer registered.
        EXPECT_FALSE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, &a));
        VAsioRegistryTestAccess::Shutdown(_registry, &a);

        EXPECT_TRUE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, &aRejoined));
        VAsioRegistryTestAccess::Shutdown(_registry, &aRejoined);
        VAsioRegistryTestAccess::Shutdown(_registry, &b);
    }
}

TEST_F(Test_VAsioRegistrySimulations, all_disconnected_handler_is_called_when_the_last_simulation_is_empty)
{
    int calls{0};
    _registry.SetAllDisconnectedHandler([&calls] { ++calls; });

    FakeVAsioPeer a{"A", "Sim1"};
    FakeVAsioPeer b{"B", "Sim2"};

    VAsioRegistryTestAccess::Announce(_registry, &a, "Sim1");
    VAsioRegistryTestAccess::Announce(_registry, &b, "Sim2");

    VAsioRegistryTestAccess::Shutdown(_registry, &a);
    EXPECT_EQ(calls, 0);

    VAsioRegistryTestAccess::Shutdown(_registry, &b);
    EXPECT_EQ(calls, 1);
}

TEST_F(Test_VAsioRegistrySimulations, all_disconnected_handler_waits_for_the_peers_of_all_generations)
{
    int calls{0};
    _registry.SetAllDisconnectedHandler([&calls] { ++calls; });

    FakeVAsioPeer a1{"A", SessionSimName};
    FakeVAsioPeer a2{"A", SessionSimName};

    VAsioRegistryTestAccess::Announce(_registry, &a1, SessionSimName);
    VAsioRegistryTestAccess::Announce(_registry, &a2, SessionSimName);

    VAsioRegistryTestAccess::Shutdown(_registry, &a1);
    EXPECT_EQ(calls, 0);
    EXPECT_TRUE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, &a2));

    VAsioRegistryTestAccess::Shutdown(_registry, &a2);
    EXPECT_EQ(calls, 1);
}

TEST_F(Test_VAsioRegistrySimulations, duplicate_autonomous_peer_is_rejected_without_spawning_a_generation)
{
    using SilKit::Services::Logging::ALoggerMessageWith;
    using SilKit::Services::Logging::Level;

    const std::string simulationName{SessionSimName};
    FakeVAsioPeer controller{"Controller", simulationName};
    FakeVAsioPeer original{"Observer", simulationName};
    FakeVAsioPeer duplicate{"Observer", simulationName};
    auto& logger{VAsioRegistryTestAccess::UseMockLogger(_registry, _originalLogger)};

    VAsioRegistryTestAccess::Announce(_registry, &controller, simulationName);
    VAsioRegistryTestAccess::SendWorkflowConfiguration(_registry, &controller, {"A"});
    VAsioRegistryTestAccess::Announce(_registry, &original, simulationName);

    const auto diagnostic{"A participant with the same name 'Observer' already exists in the simulation "
                          + simulationName};
    EXPECT_CALL(logger, ProcessLoggerMessage(ALoggerMessageWith(Level::Warn, diagnostic))).Times(1);
    EXPECT_CALL(_listener, OnGenerationCreated(simulationName, testing::_)).Times(0);
    EXPECT_CALL(duplicate, SendSilKitMsg(testing::An<SilKit::Core::SerializedMessage>()))
        .WillOnce([&diagnostic](SilKit::Core::SerializedMessage message) {
        const auto reply{message.Deserialize<SilKit::Core::ParticipantAnnouncementReply>()};
        EXPECT_EQ(reply.status, SilKit::Core::ParticipantAnnouncementReply::Status::Failed);
        EXPECT_EQ(reply.diagnostic, diagnostic);
    });

    VAsioRegistryTestAccess::Announce(_registry, &duplicate, simulationName);
    EXPECT_TRUE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, &original));
    EXPECT_FALSE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, &duplicate));
    EXPECT_FALSE(duplicate.GetServiceDescriptor().GetGeneration().has_value());

    VAsioRegistryTestAccess::Shutdown(_registry, &original);
    testing::Mock::VerifyAndClearExpectations(&duplicate);
    EXPECT_CALL(duplicate, SendSilKitMsg(testing::An<SilKit::Core::SerializedMessage>())).Times(2);
    VAsioRegistryTestAccess::Announce(_registry, &duplicate, simulationName);
    EXPECT_EQ(duplicate.GetServiceDescriptor().GetGeneration(), 1u);
    EXPECT_TRUE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, &duplicate));
}

class Test_VAsioRegistryLegacy
    : public Test_VAsioRegistrySimulations
    , public testing::WithParamInterface<std::string>
{
};

TEST_P(Test_VAsioRegistryLegacy, duplicate_is_rejected_without_disturbing_the_original_and_can_rejoin_after_shutdown)
{
    using SilKit::Services::Logging::ALoggerMessageWith;
    using SilKit::Services::Logging::Level;

    const auto& simulationName{GetParam()};
    FakeVAsioPeer original{"A", simulationName};
    FakeVAsioPeer duplicate{"A", simulationName};
    auto& logger{VAsioRegistryTestAccess::UseMockLogger(_registry, _originalLogger)};

    VAsioRegistryTestAccess::Announce(_registry, &original, simulationName);
    const auto diagnostic{"A participant with the same name 'A' already exists in the simulation " + simulationName};
    EXPECT_CALL(logger, ProcessLoggerMessage(ALoggerMessageWith(Level::Warn, diagnostic))).Times(1);
    EXPECT_CALL(duplicate, SendSilKitMsg(testing::An<SilKit::Core::SerializedMessage>()))
        .WillOnce([&diagnostic](SilKit::Core::SerializedMessage message) {
        const auto reply{message.Deserialize<SilKit::Core::ParticipantAnnouncementReply>()};
        EXPECT_EQ(reply.status, SilKit::Core::ParticipantAnnouncementReply::Status::Failed);
        EXPECT_EQ(reply.diagnostic, diagnostic);
    });

    VAsioRegistryTestAccess::Announce(_registry, &duplicate, simulationName);
    EXPECT_FALSE(original.GetServiceDescriptor().GetGeneration().has_value());
    EXPECT_FALSE(duplicate.GetServiceDescriptor().GetGeneration().has_value());
    EXPECT_TRUE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, &original));
    EXPECT_FALSE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, &duplicate));
    EXPECT_FALSE(VAsioRegistryTestAccess::HasPlacement(_registry, simulationName));

    EXPECT_CALL(logger, ProcessLoggerMessage(ALoggerMessageWith(
                            Level::Debug, "Duplicate peer 'A' has shut down, which had no participant information")))
        .Times(1);
    VAsioRegistryTestAccess::Shutdown(_registry, &duplicate);
    EXPECT_TRUE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, &original));

    VAsioRegistryTestAccess::Shutdown(_registry, &original);
    EXPECT_FALSE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, &original));
    testing::Mock::VerifyAndClearExpectations(&duplicate);
    EXPECT_CALL(duplicate, SendSilKitMsg(testing::An<SilKit::Core::SerializedMessage>())).Times(2);
    VAsioRegistryTestAccess::Announce(_registry, &duplicate, simulationName);
    EXPECT_TRUE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, &duplicate));
    EXPECT_FALSE(duplicate.GetServiceDescriptor().GetGeneration().has_value());
}

TEST_P(Test_VAsioRegistryLegacy, status_and_workflow_do_not_create_a_placement)
{
    const auto& simulationName{GetParam()};
    FakeVAsioPeer peer{"A", simulationName};
    FakeVAsioPeer controller{"Controller", simulationName};
    VAsioRegistryTestAccess::Announce(_registry, &peer, simulationName);
    VAsioRegistryTestAccess::Announce(_registry, &controller, simulationName);
    VAsioRegistryTestAccess::SendWorkflowConfiguration(_registry, &controller, {"A"});
    VAsioRegistryTestAccess::SendStatus(_registry, &peer,
                                        SilKit::Services::Orchestration::ParticipantState::ReadyToRun);
    EXPECT_FALSE(VAsioRegistryTestAccess::HasPlacement(_registry, simulationName));
}

INSTANTIATE_TEST_SUITE_P(DisabledNames, Test_VAsioRegistryLegacy,
                         testing::Values("Sim", "session/x", ".well-known/sil-kit/management",
                                         ".well-known/sil-kit/sessions", ".well-known/sil-kit/sessions/",
                                         ".well-known/sil-kit/Sessions/x", "x/.well-known/sil-kit/sessions/x"));

TEST_F(Test_VAsioRegistrySimulations, session_and_legacy_simulations_are_independent)
{
    FakeVAsioPeer session1{"A", ".well-known/sil-kit/sessions/x"};
    FakeVAsioPeer session2{"A", ".well-known/sil-kit/sessions/x"};
    FakeVAsioPeer legacy{"A", "y"};
    VAsioRegistryTestAccess::Announce(_registry, &session1, ".well-known/sil-kit/sessions/x");
    VAsioRegistryTestAccess::Announce(_registry, &legacy, "y");
    VAsioRegistryTestAccess::Announce(_registry, &session2, ".well-known/sil-kit/sessions/x");
    EXPECT_EQ(session1.GetServiceDescriptor().GetGeneration(), 1u);
    EXPECT_EQ(session2.GetServiceDescriptor().GetGeneration(), 2u);
    EXPECT_FALSE(legacy.GetServiceDescriptor().GetGeneration().has_value());
    EXPECT_FALSE(VAsioRegistryTestAccess::HasPlacement(_registry, "y"));
    EXPECT_TRUE(VAsioRegistryTestAccess::HasPlacement(_registry, ".well-known/sil-kit/sessions/x"));

    VAsioRegistryTestAccess::Shutdown(_registry, &legacy);
    EXPECT_TRUE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, &session1));
    EXPECT_TRUE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, &session2));
    VAsioRegistryTestAccess::Announce(_registry, &legacy, "y");
    VAsioRegistryTestAccess::Shutdown(_registry, &session1);
    VAsioRegistryTestAccess::Shutdown(_registry, &session2);
    EXPECT_FALSE(VAsioRegistryTestAccess::HasPlacement(_registry, ".well-known/sil-kit/sessions/x"));
    EXPECT_TRUE(VAsioRegistryTestAccess::IsPeerRegistered(_registry, &legacy));
}

TEST_F(Test_VAsioRegistrySimulations, shutdown_without_announcement_logs_at_debug_in_both_modes)
{
    using SilKit::Services::Logging::ALoggerMessageWith;
    using SilKit::Services::Logging::Level;

    auto& logger{VAsioRegistryTestAccess::UseMockLogger(_registry, _originalLogger)};
    EXPECT_CALL(logger, ProcessLoggerMessage(ALoggerMessageWith(
                            Level::Debug, "Peer 'Unknown' has shut down, which had no participant information")))
        .Times(2);
    EXPECT_CALL(logger, ProcessLoggerMessage(ALoggerMessageWith(Level::Error))).Times(0);
    for (const auto& simulationName : {"Sim", ".well-known/sil-kit/sessions/x"})
    {
        FakeVAsioPeer peer{"Unknown", simulationName};
        VAsioRegistryTestAccess::Shutdown(_registry, &peer);
        EXPECT_FALSE(VAsioRegistryTestAccess::HasPlacement(_registry, simulationName));
    }
}

} // namespace
