// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "services/logging/QueueingLogger.hpp"

namespace SilKit {
namespace Services {
namespace Logging {

void QueueingLogger::ReplayInto(ILoggerInternal& target)
{
    std::vector<LogMsg> messages;
    messages.swap(_messages);

    for (const auto& msg : messages)
    {
        LoggerMessage{&target, msg}.Dispatch();
    }
}

void QueueingLogger::ProcessLoggerMessage(const LoggerMessage& msg)
{
    LogMsg logMsg;
    logMsg.level = msg.GetLevel();
    logMsg.topic = msg.GetTopic();
    logMsg.time = log_clock::now();
    logMsg.payload = msg.GetMsgString();
    logMsg.keyValues = msg.GetKeyValues();
    Enqueue(std::move(logMsg));
}

void QueueingLogger::LogReceivedMsg(const LogMsg& msg)
{
    Enqueue(msg);
}

auto QueueingLogger::AsILogger() -> ILogger*
{
    return static_cast<ILogger*>(this);
}

void QueueingLogger::Log(Level level, Topic topic, const std::string& msg)
{
    LogMsg logMsg;
    logMsg.level = level;
    logMsg.topic = topic;
    logMsg.time = log_clock::now();
    logMsg.payload = msg;
    Enqueue(std::move(logMsg));
}

auto QueueingLogger::GetLogLevel() const -> Level
{
    return Level::Trace;
}

auto QueueingLogger::MakeMessage(Level level, Topic topic) -> LoggerMessage
{
    return LoggerMessage{this, level, topic};
}

void QueueingLogger::Log(Level level, const std::string& msg)
{
    Log(level, Topic::User, msg);
}

void QueueingLogger::Trace(const std::string& msg)
{
    Log(Level::Trace, msg);
}

void QueueingLogger::Debug(const std::string& msg)
{
    Log(Level::Debug, msg);
}

void QueueingLogger::Info(const std::string& msg)
{
    Log(Level::Info, msg);
}

void QueueingLogger::Warn(const std::string& msg)
{
    Log(Level::Warn, msg);
}

void QueueingLogger::Error(const std::string& msg)
{
    Log(Level::Error, msg);
}

void QueueingLogger::Critical(const std::string& msg)
{
    Log(Level::Critical, msg);
}

void QueueingLogger::Enqueue(LogMsg msg)
{
    _messages.emplace_back(std::move(msg));
}

} // namespace Logging
} // namespace Services
} // namespace SilKit
