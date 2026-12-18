// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include <vector>

#include "services/logging/ILoggerInternal.hpp"
#include "services/logging/LoggerMessage.hpp"
#include "core/internal/LoggingDatatypesInternal.hpp"

namespace SilKit {
namespace Services {
namespace Logging {

//! \brief Keeps every message until it is replayed into another logger.
//!
//! Used before the participant's logger exists, which is configured only after the configuration override is known.
//! Not thread-safe: use it from one thread at a time.
class QueueingLogger
    : public ILoggerInternal
    , ILogger
{
public:
    //! Dispatches the queued messages to the target, with their levels, topics and key-values, and empties the queue.
    //! The target filters them by its own levels.
    void ReplayInto(ILoggerInternal& target);

public: // ILoggerInternal
    void ProcessLoggerMessage(const LoggerMessage& msg) override;
    void LogReceivedMsg(const LogMsg& msg) override;
    auto AsILogger() -> ILogger* override;
    void Log(Level level, Topic topic, const std::string& msg) override;
    //! Trace, so that nothing is filtered before the target's levels are known.
    auto GetLogLevel() const -> Level override;
    auto MakeMessage(Level level, Topic topic) -> LoggerMessage override;

public: // ILogger
    void Log(Level level, const std::string& msg) override;
    void Trace(const std::string& msg) override;
    void Debug(const std::string& msg) override;
    void Info(const std::string& msg) override;
    void Warn(const std::string& msg) override;
    void Error(const std::string& msg) override;
    void Critical(const std::string& msg) override;

private:
    void Enqueue(LogMsg msg);

private:
    std::vector<LogMsg> _messages;
};

} // namespace Logging
} // namespace Services
} // namespace SilKit
