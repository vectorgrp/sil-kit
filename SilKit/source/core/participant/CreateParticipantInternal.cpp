// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "core/participant/CreateParticipantInternal.hpp"

#include <fmt/format.h>

#include "config/ConfigOverlay.hpp"
#include "core/participant/CreateParticipantT.hpp"
#include "core/vasio/FetchConfigOverride.hpp"
#include "services/logging/Logger.hpp"
#include "services/logging/QueueingLogger.hpp"

#include "silkit/participant/exception.hpp"

namespace SilKit {
namespace Core {

namespace {

//! Reports a failure before the participant and its logger exist. Nothing has been overridden at that point, so the
//! authored logging configuration reports it, as the participant's logger would have before.
void ReportBootstrapFailure(const ValidateAndSanitizeConfigResult& validated,
                            Services::Logging::QueueingLogger& bootstrapLog)
{
    Services::Logging::Logger logger{validated.participantConfiguration.participantName,
                                     validated.participantConfiguration.logging};

    for (const auto& logMessage : validated.logMessages)
    {
        logger.MakeMessage(logMessage.first, Services::Logging::Topic::Participant)
            .SetMessage(logMessage.second)
            .Dispatch();
    }

    bootstrapLog.ReplayInto(logger);
}

//! Applies what the registry answered to the configuration. The configuration stays untouched if this throws, so
//! the authored logging configuration can still report the failure.
void ApplyConfigOverrideReply(Services::Logging::ILoggerInternal& logger, const ConfigOverrideReply& reply,
                              Config::ParticipantConfiguration& configuration)
{
    namespace Log = Services::Logging;

    switch (reply.status)
    {
    case ConfigOverrideReply::Status::Success:
        if (reply.overlay.empty())
        {
            // Not merged: an empty overlay is no JSON object, and merging one would only round-trip the configuration.
            logger.MakeMessage(Log::Level::Debug, Log::Topic::Participant)
                .SetMessage("The registry has no configuration override for this participant")
                .Dispatch();
            break;
        }
        logger.MakeMessage(Log::Level::Info, Log::Topic::Participant)
            .SetMessage("Applying the configuration override of {} bytes received from the registry",
                        reply.overlay.size())
            .Dispatch();
        logger.MakeMessage(Log::Level::Debug, Log::Topic::Participant)
            .SetMessage("Configuration override: {}", reply.overlay)
            .Dispatch();
        // Throws a ConfigurationError for an overlay that is malformed or yields an invalid configuration.
        {
            std::vector<std::string> warnings;
            configuration = Config::ApplyConfigOverlay(configuration, reply.overlay, warnings);
            for (const auto& warning : warnings)
            {
                logger.MakeMessage(Log::Level::Warn, Log::Topic::Participant).SetMessage("{}", warning).Dispatch();
            }
        }
        break;
    case ConfigOverrideReply::Status::Failed:
        throw SilKitError{fmt::format("The registry failed the configuration override request: {}",
                                      reply.diagnostic.empty() ? "(no diagnostic message was delivered)"
                                                               : reply.diagnostic)};
    default:
        // Also covers status values added by newer registries.
        logger.MakeMessage(Log::Level::Warn, Log::Topic::Participant)
            .SetMessage("Received a ConfigOverrideReply with unknown status {} from the registry",
                        static_cast<int>(reply.status))
            .Dispatch();
        break;
    }
}

} // namespace

auto CreateParticipantInternal(std::shared_ptr<SilKit::Config::IParticipantConfiguration> participantConfig,
                               const std::string& participantName,
                               const std::string& registryUri) -> std::unique_ptr<IParticipantInternal>
{
    auto validated = ValidateAndSanitizeConfig(std::move(participantConfig), participantName, registryUri);

    // Fetching only reads the settings needed to reach the registry, see FetchConfigOverride. Its log messages are
    // kept until the participant's logger exists.
    Services::Logging::QueueingLogger bootstrapLog;
    try
    {
        const auto result = FetchConfigOverride(validated.participantConfiguration, bootstrapLog);
        switch (result.outcome)
        {
        case ConfigOverrideFetchResult::Outcome::Replied:
            // Merges into a copy and assigns on success, so a rejected overlay leaves the authored configuration for
            // ReportBootstrapFailure.
            ApplyConfigOverrideReply(bootstrapLog, result.reply, validated.participantConfiguration);
            break;
        case ConfigOverrideFetchResult::Outcome::ConnectFailed:
            // The participant could not join the simulation either, so fail here instead of retrying.
            throw SilKitError{"ERROR: Failed to connect to SIL Kit Registry"};
        case ConfigOverrideFetchResult::Outcome::TimedOut:
        case ConfigOverrideFetchResult::Outcome::ConnectionClosed:
            // Registries without the feature do not reply. The participant continues without an override.
            break;
        }
    }
    catch (...)
    {
        ReportBootstrapFailure(validated, bootstrapLog);
        throw;
    }

    auto participant = CreateParticipantT<VAsioConnection>(std::move(validated));
    bootstrapLog.ReplayInto(*participant->GetLoggerInternal());
    return participant;
}

} // namespace Core
} // namespace SilKit
