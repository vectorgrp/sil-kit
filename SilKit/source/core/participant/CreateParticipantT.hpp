// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include "core/participant/ValidateAndSanitizeConfig.hpp"
#include "core/participant/Participant.hpp"

namespace SilKit {
namespace Core {

template <typename ConnectionT, typename... Args>
auto CreateParticipantT(std::shared_ptr<SilKit::Config::IParticipantConfiguration> participantConfig,
                        const std::string& participantName, const std::string& registryUri,
                        Args&&... args) -> std::unique_ptr<Participant<ConnectionT>>;

//! For a configuration that has already been validated and sanitized. Replays its log messages into the new
//! participant's logger.
template <typename ConnectionT, typename... Args>
auto CreateParticipantT(ValidateAndSanitizeConfigResult result, Args&&... args)
    -> std::unique_ptr<Participant<ConnectionT>>;

// ================================================================================
//  Inline Implementations
// ================================================================================

template <typename ConnectionT, typename... Args>
auto CreateParticipantT(std::shared_ptr<SilKit::Config::IParticipantConfiguration> participantConfig,
                        const std::string& participantName, const std::string& registryUri,
                        Args&&... args) -> std::unique_ptr<Participant<ConnectionT>>
{
    return CreateParticipantT<ConnectionT>(
        ValidateAndSanitizeConfig(std::move(participantConfig), participantName, registryUri),
        std::forward<Args>(args)...);
}

template <typename ConnectionT, typename... Args>
auto CreateParticipantT(ValidateAndSanitizeConfigResult result, Args&&... args)
    -> std::unique_ptr<Participant<ConnectionT>>
{
    auto&& participant = std::make_unique<Participant<ConnectionT>>(std::move(result.participantConfiguration),
                                                                    std::forward<Args>(args)...);

    auto* logger = participant->GetLoggerInternal();
    for (const auto& logMessage : result.logMessages)
    {
        logger->MakeMessage(logMessage.first, TopicOf(*participant))
            .SetMessage(logMessage.second)
            .Dispatch();
    }

    return std::move(participant);
}

} // namespace Core
} // namespace SilKit