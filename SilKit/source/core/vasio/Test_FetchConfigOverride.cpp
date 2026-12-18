// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "core/vasio/FetchConfigOverride.hpp"

#include <chrono>
#include <future>
#include <memory>
#include <optional>
#include <thread>

#include "core/vasio/PeerMetrics.hpp"
#include "core/vasio/ReceiveBlobPool.hpp"
#include "core/vasio/SerializedMessage.hpp"
#include "core/vasio/VAsioPeer.hpp"
#include "core/vasio/io/MakeAsioIoContext.hpp"
#include "services/logging/MockLogger.hpp"
#include "util/Uri.hpp"

#include "gtest/gtest.h"
#include "gmock/gmock.h"

using namespace SilKit::Core;

using testing::NiceMock;

namespace {

//! Answers the first ConfigOverrideRequest it receives with the given reply, or closes the connection if there is none,
//! on its own I/O thread. A silent registry does neither, like a registry that does not know the request.
class FakeRegistry final
    : private IAcceptorListener
    , private IVAsioPeerListener
{
public:
    explicit FakeRegistry(std::optional<ConfigOverrideReply> reply, bool silent = false)
        : _reply{std::move(reply)}
        , _silent{silent}
        , _request{_requestPromise.get_future()}
        , _ioContext{VSilKit::MakeAsioIoContext(VSilKit::AsioSocketOptions{})}
    {
        _ioContext->SetLogger(_logger);

        _acceptor = _ioContext->MakeTcpAcceptor("127.0.0.1", 0);
        _acceptor->SetListener(*this);
        _acceptor->AsyncAccept({});
        _port = Uri::Parse(_acceptor->GetLocalEndpoint()).Port();

        _ioThread = std::thread{[this] { _ioContext->Run(); }};
    }

    ~FakeRegistry()
    {
        _ioContext->Post([this] {
            _acceptor->Shutdown();
            if (_peer != nullptr)
            {
                _peer->Shutdown();
            }
        });
        _ioThread.join();
    }

    auto RegistryUri() const -> std::string
    {
        return "silkit://127.0.0.1:" + std::to_string(_port) + "/sim/name";
    }

    //! The request received, once it has been answered.
    auto Request() -> ConfigOverrideRequest
    {
        return _request.get();
    }

private: // IAcceptorListener
    void OnAsyncAcceptSuccess(IAcceptor&, std::unique_ptr<IRawByteStream> stream) override
    {
        _peer = std::make_unique<VAsioPeer>(static_cast<IVAsioPeerListener*>(this), _ioContext.get(),
                                            std::move(stream), &_logger, std::make_unique<VSilKit::NoMetrics>(),
                                            &_receiveBlobPool);
        _peer->StartAsyncRead();
    }

    void OnAsyncAcceptFailure(IAcceptor&) override {}

private: // IVAsioPeerListener
    void OnSocketData(IVAsioPeer* from, SerializedMessage& buffer) override
    {
        _requestPromise.set_value(buffer.Deserialize<ConfigOverrideRequest>());
        if (_silent)
        {
            return;
        }

        if (_reply.has_value())
        {
            from->SendSilKitMsg(SerializedMessage{*_reply});
        }
        else
        {
            from->Shutdown();
        }
    }

    void OnPeerShutdown(IVAsioPeer*) override {}

private:
    std::optional<ConfigOverrideReply> _reply;
    bool _silent;
    std::promise<ConfigOverrideRequest> _requestPromise;
    std::future<ConfigOverrideRequest> _request;

    NiceMock<SilKit::Services::Logging::MockLogger> _logger;
    ReceiveBlobPool _receiveBlobPool{false};
    std::unique_ptr<IIoContext> _ioContext;
    std::unique_ptr<IAcceptor> _acceptor;
    std::unique_ptr<IVAsioPeer> _peer;
    uint16_t _port{0};
    std::thread _ioThread;
};

auto MakeConfig(const std::string& registryUri) -> SilKit::Config::ParticipantConfiguration
{
    SilKit::Config::ParticipantConfiguration config;
    config.participantName = "ECU_FL";
    config.middleware.registryUri = registryUri;
    config.middleware.connectAttempts = 1;
    config.middleware.connectTimeoutSeconds = 5.0;
    config.middleware.enableDomainSockets = false;
    return config;
}

} // namespace

TEST(Test_FetchConfigOverride, returns_the_reply_to_a_request_naming_the_participant_and_simulation)
{
    ConfigOverrideReply reply{};
    reply.status = ConfigOverrideReply::Status::Success;
    reply.overlay = R"({"CanControllers":[{"Name":"EDTDemo_CAN","Network":"CAN_Front"}]})";
    FakeRegistry registry{reply};

    NiceMock<SilKit::Services::Logging::MockLogger> logger;
    const auto result = FetchConfigOverride(MakeConfig(registry.RegistryUri()), logger);

    ASSERT_EQ(result.outcome, ConfigOverrideFetchResult::Outcome::Replied);
    EXPECT_EQ(result.reply.status, ConfigOverrideReply::Status::Success);
    EXPECT_EQ(result.reply.overlay, reply.overlay);

    const auto request = registry.Request();
    EXPECT_EQ(request.participantName, "ECU_FL");
    EXPECT_EQ(request.simulationName, "sim/name");
}

TEST(Test_FetchConfigOverride, returns_a_failed_reply_of_a_registry_with_an_unsupported_protocol_version)
{
    // As for the failed ParticipantAnnouncementReply, the diagnostic must reach the caller even if the registry speaks
    // a protocol version that this library does not support.
    ConfigOverrideReply reply{};
    reply.messageHeader = MakeRegistryMsgHeader(ProtocolVersion{99, 0});
    reply.status = ConfigOverrideReply::Status::Failed;
    reply.diagnostic = "protocol version 99.0 is not supported";
    FakeRegistry registry{reply};

    NiceMock<SilKit::Services::Logging::MockLogger> logger;
    const auto result = FetchConfigOverride(MakeConfig(registry.RegistryUri()), logger);

    ASSERT_EQ(result.outcome, ConfigOverrideFetchResult::Outcome::Replied);
    EXPECT_EQ(result.reply.status, ConfigOverrideReply::Status::Failed);
    EXPECT_EQ(result.reply.diagnostic, reply.diagnostic);
}

TEST(Test_FetchConfigOverride, reports_a_registry_that_closes_the_connection_without_replying)
{
    FakeRegistry registry{std::nullopt};

    NiceMock<SilKit::Services::Logging::MockLogger> logger;
    const auto result = FetchConfigOverride(MakeConfig(registry.RegistryUri()), logger);

    EXPECT_EQ(result.outcome, ConfigOverrideFetchResult::Outcome::ConnectionClosed);
}

TEST(Test_FetchConfigOverride, times_out_on_a_registry_that_does_not_answer_the_request)
{
    FakeRegistry registry{std::nullopt, /* silent */ true};

    NiceMock<SilKit::Services::Logging::MockLogger> logger;
    const auto start = std::chrono::steady_clock::now();
    const auto result = FetchConfigOverride(MakeConfig(registry.RegistryUri()), logger);
    const auto waited = std::chrono::steady_clock::now() - start;

    EXPECT_EQ(result.outcome, ConfigOverrideFetchResult::Outcome::TimedOut);
    EXPECT_GE(waited, std::chrono::milliseconds{500});
}

TEST(Test_FetchConfigOverride, reports_an_unreachable_registry)
{
    // Nothing listens on port 1, so the connection is refused.
    NiceMock<SilKit::Services::Logging::MockLogger> logger;
    const auto result = FetchConfigOverride(MakeConfig("silkit://127.0.0.1:1"), logger);

    EXPECT_EQ(result.outcome, ConfigOverrideFetchResult::Outcome::ConnectFailed);
}
