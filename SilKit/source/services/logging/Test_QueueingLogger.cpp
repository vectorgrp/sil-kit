// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "services/logging/QueueingLogger.hpp"
#include "services/logging/MockLogger.hpp"

#include "gtest/gtest.h"
#include "gmock/gmock.h"

namespace {

using namespace SilKit::Services::Logging;

using testing::_;
using testing::AllOf;
using testing::ElementsAre;
using testing::Eq;
using testing::Pair;
using testing::Property;
using testing::Return;

TEST(Test_QueueingLogger, replay_keeps_level_topic_message_and_key_values)
{
    QueueingLogger queue;
    queue.MakeMessage(Level::Warn, Topic::Asio).SetMessage("hello {}", 42).AddKeyValue("key", "value").Dispatch();

    MockLogger target;
    EXPECT_CALL(target,
                ProcessLoggerMessage(AllOf(Property(&LoggerMessage::GetLevel, Eq(Level::Warn)),
                                           Property(&LoggerMessage::GetTopic, Eq(Topic::Asio)),
                                           Property(&LoggerMessage::GetMsgString, Eq("hello 42")),
                                           Property(&LoggerMessage::GetKeyValues, ElementsAre(Pair("key", "value"))))))
        .Times(1);

    queue.ReplayInto(target);
}

TEST(Test_QueueingLogger, replay_keeps_the_order)
{
    QueueingLogger queue;
    queue.Log(Level::Info, Topic::Participant, "first");
    queue.Info("second");

    MockLogger target;
    testing::InSequence sequence;
    EXPECT_CALL(target, ProcessLoggerMessage(ALoggerMessageWith(Level::Info, "first"))).Times(1);
    EXPECT_CALL(target, ProcessLoggerMessage(ALoggerMessageWith(Level::Info, "second"))).Times(1);

    queue.ReplayInto(target);
}

TEST(Test_QueueingLogger, the_target_filters_by_its_level)
{
    QueueingLogger queue;
    queue.Debug("too detailed");
    queue.Error("important");

    MockLogger target;
    ON_CALL(target, GetLogLevel()).WillByDefault(Return(Level::Info));
    EXPECT_CALL(target, ProcessLoggerMessage(ALoggerMessageWith(Level::Error, "important"))).Times(1);

    queue.ReplayInto(target);
}

TEST(Test_QueueingLogger, replay_empties_the_queue)
{
    QueueingLogger queue;
    queue.Info("once");

    MockLogger first;
    EXPECT_CALL(first, ProcessLoggerMessage(_)).Times(1);
    queue.ReplayInto(first);

    MockLogger second;
    EXPECT_CALL(second, ProcessLoggerMessage(_)).Times(0);
    queue.ReplayInto(second);
}

} // namespace
