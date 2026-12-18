// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "core/vasio/FetchConfigOverride.hpp"

#include <algorithm>
#include <chrono>
#include <memory>

#include "core/internal/ProtocolVersion.hpp"
#include "core/vasio/ConnectPeer.hpp"
#include "core/vasio/IConnectPeer.hpp"
#include "core/vasio/IVAsioPeer.hpp"
#include "core/vasio/PeerMetrics.hpp"
#include "core/vasio/ReceiveBlobPool.hpp"
#include "core/vasio/SerializedMessage.hpp"
#include "core/vasio/VAsioConnection.hpp"
#include "core/vasio/VAsioPeer.hpp"
#include "core/vasio/VAsioProtocolVersion.hpp"
#include "core/vasio/io/IIoContext.hpp"
#include "core/vasio/io/MakeAsioIoContext.hpp"
#include "services/logging/LoggerMessage.hpp"
#include "util/Uri.hpp"

namespace Log = SilKit::Services::Logging;

using namespace std::chrono_literals;

namespace SilKit {
namespace Core {

namespace {

constexpr auto kTopic = Log::Topic::Asio;

//! One request and reply exchange, run entirely on the calling thread.
//!
//! The I/O context has no work guard, so Run() returns once nothing is pending. Every way the exchange can end (reply,
//! timeout, the registry closing the connection, failing to connect) must therefore shut down all that is pending.
class ConfigOverrideExchange final
    : private IConnectPeerListener
    , private IVAsioPeerListener
    , private ITimerListener
{
    using Outcome = ConfigOverrideFetchResult::Outcome;

public:
    ConfigOverrideExchange(const Config::ParticipantConfiguration& config, Log::ILoggerInternal& logger)
        : _config{config}
        , _logger{logger}
        , _ioContext{MakeAsioIoContext(VAsioConnection::MakeAsioSocketOptionsFromConfiguration(config))}
    {
        _ioContext->SetLogger(_logger);
    }

    auto Fetch() -> ConfigOverrideFetchResult
    {
        _logger.MakeMessage(Log::Level::Debug, kTopic)
            .SetMessage("Connecting to SIL Kit Registry to request the configuration override")
            .Dispatch();

        const auto& middleware = _config.middleware;
        const auto registryPeerInfo =
            VAsioConnection::MakeRegistryPeerInfo(middleware.registryUri, middleware.enableDomainSockets);

        _connectRegistry =
            std::make_unique<ConnectPeer>(_ioContext.get(), &_logger, registryPeerInfo, middleware.enableDomainSockets);
        _connectRegistry->SetListener(*this);
        _connectRegistry->AsyncConnect(static_cast<size_t>(middleware.connectAttempts),
                                       VAsioConnection::GetConnectTimeout(_config));

        _ioContext->Run();

        return std::move(_result);
    }

private: // IConnectPeerListener
    void OnConnectPeerSuccess(IConnectPeer&, VAsioPeerInfo peerInfo, std::unique_ptr<IRawByteStream> stream) override
    {
        // The I/O context has no work guard: start reading before returning, or it may run out of work and stop.
        _registry = std::make_unique<VAsioPeer>(static_cast<IVAsioPeerListener*>(this), _ioContext.get(),
                                                std::move(stream), &_logger, std::make_unique<VSilKit::NoMetrics>(),
                                                &_receiveBlobPool);
        _registry->SetInfo(std::move(peerInfo));
        _registry->StartAsyncRead();

        _logger.MakeMessage(Log::Level::Debug, kTopic)
            .SetMessage("Connected to registry at '{}' via '{}' to request the configuration override",
                        _registry->GetRemoteAddress(), _registry->GetLocalAddress())
            .Dispatch();

        SendRequest();

        // Registries that do not know the request never reply to it. The wait is kept short, because it delays every
        // participant that connects to such a registry.
        const auto timeout = std::min(500ms, VAsioConnection::GetConnectTimeout(_config));
        _logger.MakeMessage(Log::Level::Debug, kTopic)
            .SetMessage("Waiting {}ms for the registry to reply to the configuration override request",
                        timeout.count())
            .AddKeyValue(Log::Keys::waitingTime, timeout.count())
            .Dispatch();

        _replyTimer = _ioContext->MakeTimer();
        _replyTimer->SetListener(*this);
        _replyTimer->AsyncWaitFor(timeout);
    }

    void OnConnectPeerFailure(IConnectPeer&, VAsioPeerInfo peerInfo) override
    {
        // Nothing is pending anymore, so Run() returns with the result still being ConnectFailed.
        VAsioConnection::LogRegistryConnectFailure(_logger, kTopic, peerInfo, _config.middleware.connectAttempts);
    }

private: // IVAsioPeerListener
    void OnSocketData(IVAsioPeer*, SerializedMessage& buffer) override
    {
        if (_done)
        {
            return;
        }

        if (buffer.GetMessageKind() != VAsioMsgKind::SilKitRegistryMessage
            || buffer.GetRegistryKind() != RegistryMessageKind::ConfigOverrideReply)
        {
            _logger.MakeMessage(Log::Level::Debug, kTopic)
                .SetMessage("Ignoring message that is not a ConfigOverrideReply")
                .Dispatch();
            return;
        }

        // The reply arrives before any protocol version is negotiated, so check its preamble before deserializing it.
        // The protocol version is not checked: the layout does not depend on it, and nothing else is exchanged on this
        // connection.
        const auto header = buffer.GetRegistryMessageHeader();
        if (header.preamble != REGISTRY_MESSAGE_HEADER_PREAMBLE_VALUE)
        {
            _logger.MakeMessage(Log::Level::Warn, kTopic)
                .SetMessage("Ignoring ConfigOverrideReply from the registry with invalid preamble {}", header.preamble)
                .Dispatch();
            return;
        }

        Finish(Outcome::Replied, buffer.Deserialize<ConfigOverrideReply>());
    }

    void OnPeerShutdown(IVAsioPeer*) override
    {
        if (_done)
        {
            return;
        }

        _logger.MakeMessage(Log::Level::Debug, kTopic)
            .SetMessage("The registry closed the connection before replying to the configuration override request")
            .Dispatch();
        Finish(Outcome::ConnectionClosed);
    }

private: // ITimerListener
    void OnTimerExpired(ITimer&) override
    {
        // A cancelled timer can still expire, if its handler was already queued.
        if (_done)
        {
            return;
        }

        _logger.MakeMessage(Log::Level::Debug, kTopic)
            .SetMessage("The registry did not reply to the configuration override request in time")
            .Dispatch();
        Finish(Outcome::TimedOut);
    }

private:
    void SendRequest()
    {
        ConfigOverrideRequest request;
        // The registry negotiates the protocol version from this header, as it does for the announcement.
        request.messageHeader = MakeRegistryMsgHeader(CurrentProtocolVersion());
        request.simulationName = Uri{_config.middleware.registryUri}.Path();
        request.participantName = _config.participantName;

        _logger.MakeMessage(Log::Level::Debug, kTopic)
            .SetMessage("Requesting the configuration override of participant '{}' in simulation '{}'",
                        request.participantName, request.simulationName)
            .Dispatch();

        _registry->SendSilKitMsg(SerializedMessage{request});
    }

    //! Ends the exchange. Only the first call counts.
    void Finish(Outcome outcome, ConfigOverrideReply reply = {})
    {
        if (_done)
        {
            return;
        }

        _done = true;
        _result.outcome = outcome;
        _result.reply = std::move(reply);
        _replyTimer->Shutdown();
        _registry->Shutdown();
    }

private:
    const Config::ParticipantConfiguration& _config;
    Log::ILoggerInternal& _logger;

    //! Declared before the peer, which reads received messages into it.
    ReceiveBlobPool _receiveBlobPool{false};
    std::unique_ptr<IIoContext> _ioContext;
    std::unique_ptr<IConnectPeer> _connectRegistry;
    std::unique_ptr<IVAsioPeer> _registry;
    std::unique_ptr<ITimer> _replyTimer;

    bool _done{false};
    //! Stays ConnectFailed unless the connection was established.
    ConfigOverrideFetchResult _result;
};

} // namespace

auto FetchConfigOverride(const Config::ParticipantConfiguration& config, Log::ILoggerInternal& logger)
    -> ConfigOverrideFetchResult
{
    ConfigOverrideExchange exchange{config, logger};
    return exchange.Fetch();
}

} // namespace Core
} // namespace SilKit
