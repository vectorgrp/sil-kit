// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include "config/ParticipantConfiguration.hpp"
#include "core/vasio/VAsioDatatypes.hpp"
#include "services/logging/ILoggerInternal.hpp"

namespace SilKit {
namespace Core {

struct ConfigOverrideFetchResult
{
    enum class Outcome
    {
        ConnectFailed,
        TimedOut,
        ConnectionClosed,
        Replied,
    };

    Outcome outcome{Outcome::ConnectFailed};
    //! Only valid for Outcome::Replied.
    ConfigOverrideReply reply;
};

//! \brief Fetches a participant's configuration override from the registry
//!
//! The wait for the reply starts once the connection is established, and is 500ms, or the connect timeout if that is
//! smaller. Reaching the registry takes up to the connect attempts times the connect timeout.
//!
//! Unexpected errors, for example a malformed message from the registry, are thrown.
auto FetchConfigOverride(const Config::ParticipantConfiguration& config, Services::Logging::ILoggerInternal& logger)
    -> ConfigOverrideFetchResult;

} // namespace Core
} // namespace SilKit
