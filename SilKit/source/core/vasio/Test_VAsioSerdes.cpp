// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "core/vasio/VAsioSerdes.hpp"

#include <chrono>

#include "gtest/gtest.h"

using namespace std::chrono_literals;

namespace SilKit {
namespace Core {

static bool operator==(const VAsioPeerInfo& lhs, const VAsioPeerInfo& rhs)
{
    return lhs.participantId == rhs.participantId && lhs.participantName == rhs.participantName
           && lhs.acceptorUris == rhs.acceptorUris && lhs.capabilities == rhs.capabilities;
}

static bool operator==(const ParticipantAnnouncement& lhs, const ParticipantAnnouncement& rhs)
{
    return lhs.messageHeader == rhs.messageHeader && lhs.peerInfo == rhs.peerInfo;
}

static bool operator==(const ParticipantAnnouncementReply& lhs, const ParticipantAnnouncementReply& rhs)
{
    return lhs.subscribers == rhs.subscribers;
}

static bool operator==(const KnownParticipants& lhs, const KnownParticipants& rhs)
{
    return lhs.messageHeader == rhs.messageHeader && lhs.peerInfos == rhs.peerInfos;
}

static bool operator==(const ConfigOverrideRequest& lhs, const ConfigOverrideRequest& rhs)
{
    return lhs.messageHeader == rhs.messageHeader && lhs.simulationName == rhs.simulationName
           && lhs.participantName == rhs.participantName;
}

static bool operator==(const ConfigOverrideReply& lhs, const ConfigOverrideReply& rhs)
{
    return lhs.messageHeader == rhs.messageHeader && lhs.status == rhs.status && lhs.overlay == rhs.overlay
           && lhs.diagnostic == rhs.diagnostic;
}

} // namespace Core
} // namespace SilKit

namespace {

using namespace SilKit::Core;

auto MakePeerInfo() -> VAsioPeerInfo
{
    VAsioPeerInfo in{};
    in.participantId = 1234;
    in.participantName = "Test";
    in.acceptorUris.push_back("local:///tmp/participant1");
    in.acceptorUris.push_back("tcp://localhost");
    in.capabilities = "compression=gzip;future-proof=true";
    return in;
}

TEST(Test_VAsioSerdes, vasio_participantAnouncement)
{
    MessageBuffer buffer;
    ParticipantAnnouncement in{}, out{};

    in.messageHeader = RegistryMsgHeader{};
    in.peerInfo = MakePeerInfo();

    ASSERT_NE(in.messageHeader.versionHigh, 0);
    ASSERT_EQ(in.peerInfo.participantName, "Test");
    Serialize(buffer, in);
    Deserialize(buffer, out);

    EXPECT_EQ(in, out);
}

auto MakeSubscriber() -> VAsioMsgSubscriber
{
    VAsioMsgSubscriber out;
    out.msgTypeName = "TypeName";
    out.networkName = "networkName";
    out.receiverIdx = 1234;
    out.version = 12;
    return out;
}

TEST(Test_VAsioSerdes, vasio_VasioMsgSubscribers)
{
    MessageBuffer buffer;
    VAsioMsgSubscriber in = MakeSubscriber();
    VAsioMsgSubscriber out{};

    Serialize(buffer, in);
    Deserialize(buffer, out);

    EXPECT_EQ(in, out);
}
TEST(Test_VAsioSerdes, vasio_participantAnouncementReply)
{
    MessageBuffer buffer;
    ParticipantAnnouncementReply in{}, out{};

    for (auto i = 0; i < 10; i++)
    {
        in.subscribers.push_back(MakeSubscriber());
    }

    Serialize(buffer, in);
    Deserialize(buffer, out);

    EXPECT_EQ(in, out);
}

TEST(Test_VAsioSerdes, vasio_knownParticipants)
{
    MessageBuffer buffer;
    KnownParticipants in{};
    KnownParticipants out{};

    in.messageHeader = RegistryMsgHeader{};
    for (auto i = 0; i < 10; i++)
    {
        VAsioPeerInfo vpi;
        vpi.participantId = i;
        vpi.participantName = "VPI" + std::to_string(i);
        vpi.acceptorUris.push_back("local://localhost");
        in.peerInfos.emplace_back(std::move(vpi));
    }

    Serialize(buffer, in);
    Deserialize(buffer, out);

    EXPECT_EQ(in, out);
}

TEST(Test_VAsioSerdes, vasio_configOverrideRequest)
{
    MessageBuffer buffer;
    ConfigOverrideRequest in{}, out{};

    in.simulationName = "sim/generation1";
    in.participantName = "ECU_FL";

    ASSERT_NE(in.messageHeader.versionHigh, 0);
    Serialize(buffer, in);
    Deserialize(buffer, out);

    EXPECT_EQ(in, out);
}

TEST(Test_VAsioSerdes, vasio_configOverrideRequest_ignores_trailing_fields)
{
    // A later version may append fields; an older reader must still read the known ones.
    MessageBuffer buffer;
    ConfigOverrideRequest in{}, out{};
    in.simulationName = "sim";
    in.participantName = "ECU_FL";

    Serialize(buffer, in);
    buffer << std::string{"field from the future"};
    Deserialize(buffer, out);

    EXPECT_EQ(in, out);
}

TEST(Test_VAsioSerdes, vasio_configOverrideRequest_truncated_throws)
{
    MessageBuffer buffer;
    ConfigOverrideRequest in{};
    in.simulationName = "sim";
    in.participantName = "ECU_FL";
    Serialize(buffer, in);

    auto bytes = buffer.ReleaseStorage();
    bytes.resize(bytes.size() - 1);

    MessageBuffer truncated{std::move(bytes)};
    ConfigOverrideRequest out{};
    EXPECT_THROW(Deserialize(truncated, out), SilKit::Core::end_of_buffer);
}

TEST(Test_VAsioSerdes, vasio_configOverrideReply)
{
    for (const auto status : {ConfigOverrideReply::Status::Failed, ConfigOverrideReply::Status::Success})
    {
        MessageBuffer buffer;
        ConfigOverrideReply in{}, out{};

        in.status = status;
        in.overlay = R"({"CanControllers":[{"Name":"EDTDemo_CAN","Network":"CAN_Front"}]})";
        in.diagnostic = "some diagnostic";

        Serialize(buffer, in);
        Deserialize(buffer, out);

        EXPECT_EQ(in, out);
    }
}

TEST(Test_VAsioSerdes, vasio_configOverrideReply_defaults_to_failed)
{
    EXPECT_EQ(ConfigOverrideReply{}.status, ConfigOverrideReply::Status::Failed);
}

} // namespace
