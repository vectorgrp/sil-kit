// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "services/can/CanSerdes.hpp"
#include "services/can/CanDatatypesUtils.hpp"

#include <chrono>

#include "gtest/gtest.h"

using namespace std::chrono_literals;

TEST(Test_CanSerdes, SimCan_CanMessage)
{
    using namespace SilKit::Services::Can;
    SilKit::Core::MessageBuffer buffer;

    WireCanFrameEvent in{};
    WireCanFrameEvent out;

    std::string payload{"TEST"};
    in.timestamp = 13ns;
    in.frame.canId = 7;
    in.frame.flags |=
        static_cast<CanFrameFlagMask>(CanFrameFlag::Ide) | static_cast<CanFrameFlagMask>(CanFrameFlag::Fdf)
        | static_cast<CanFrameFlagMask>(CanFrameFlag::Esi) | static_cast<CanFrameFlagMask>(CanFrameFlag::Sec)
        | static_cast<CanFrameFlagMask>(CanFrameFlag::Xlf);
    in.frame.dlc = 5;
    in.frame.sdt = 123;
    in.frame.vcid = 89;
    in.frame.af = 0xCAFECAFE;
    in.frame.dataField = std::vector<uint8_t>{payload.begin(), payload.end()};
    in.userContext = (void*)((size_t)0xcafecafe);

    Serialize(buffer, in);
    Deserialize(buffer, out);

    EXPECT_EQ(in.timestamp, out.timestamp);
    EXPECT_EQ(in.frame.canId, out.frame.canId);
    EXPECT_EQ(in.frame.flags, out.frame.flags);
    EXPECT_EQ(in.frame.dlc, out.frame.dlc);
    EXPECT_EQ(in.frame.sdt, out.frame.sdt);
    EXPECT_EQ(in.frame.vcid, out.frame.vcid);
    EXPECT_EQ(in.frame.af, out.frame.af);
    EXPECT_TRUE(SilKit::Util::ItemsAreEqual(in.frame.dataField, out.frame.dataField));
    EXPECT_EQ(in.userContext, out.userContext);
}

TEST(Test_CanSerdes, SimCan_CanTransmitAcknowledge)
{
    using namespace SilKit::Services::Can;
    SilKit::Core::MessageBuffer buffer;

    CanFrameTransmitEvent in;
    CanFrameTransmitEvent out;

    in.timestamp = 13ns;
    in.status = CanTransmitStatus::Transmitted;
    in.userContext = (void*)((size_t)0xcafecafe);

    Serialize(buffer, in);
    Deserialize(buffer, out);

    EXPECT_EQ(in.timestamp, out.timestamp);
    EXPECT_EQ(in.status, out.status);
    EXPECT_EQ(in.userContext, out.userContext);
}

TEST(Test_CanSerdes, SimCan_CanControllerStatus)
{
    using namespace SilKit::Services::Can;
    SilKit::Core::MessageBuffer buffer;

    CanControllerStatus in;
    CanControllerStatus out;

    in.timestamp = 13ns;
    in.controllerState = CanControllerState::Started;
    in.errorState = CanErrorState::ErrorActive;

    Serialize(buffer, in);
    Deserialize(buffer, out);

    EXPECT_EQ(in.timestamp, out.timestamp);
    EXPECT_EQ(in.controllerState, out.controllerState);
    EXPECT_EQ(in.errorState, out.errorState);
}

TEST(Test_CanSerdes, SimCan_CanConfigureBaudrate)
{
    using namespace SilKit::Services::Can;
    SilKit::Core::MessageBuffer buffer;

    CanConfigureBaudrate in;
    CanConfigureBaudrate out;

    in.baudRate = 123;
    in.fdBaudRate = 4294967295;

    Serialize(buffer, in);
    Deserialize(buffer, out);

    EXPECT_EQ(in.baudRate, out.baudRate);
    EXPECT_EQ(in.fdBaudRate, out.fdBaudRate);
}

TEST(Test_CanSerdes, SimCan_CanSetControllerMode)
{
    using namespace SilKit::Services::Can;
    SilKit::Core::MessageBuffer buffer;

    CanSetControllerMode in;
    CanSetControllerMode out;

    in.flags.resetErrorHandling = 1;
    in.flags.cancelTransmitRequests = 0;
    in.mode = CanControllerState::Started;

    Serialize(buffer, in);
    Deserialize(buffer, out);

    EXPECT_EQ(in.flags.resetErrorHandling, out.flags.resetErrorHandling);
    EXPECT_EQ(in.flags.cancelTransmitRequests, out.flags.cancelTransmitRequests);
    EXPECT_EQ(in.mode, out.mode);
}

TEST(Test_CanSerdes, SimCan_CanMessage_with_max_transmit_attempts)
{
    using namespace SilKit::Services::Can;
    SilKit::Core::MessageBuffer buffer;

    WireCanFrameEvent in{};
    WireCanFrameEvent out{};

    in.frame.canId = 7;
    in.maxTransmitAttempts = 1;

    Serialize(buffer, in);
    Deserialize(buffer, out);

    EXPECT_EQ(out.frame.canId, 7u);
    EXPECT_EQ(out.maxTransmitAttempts, 1u);
}

TEST(Test_CanSerdes, SimCan_CanMessage_with_checksums)
{
    using namespace SilKit::Services::Can;
    SilKit::Core::MessageBuffer buffer;

    WireCanFrameEvent in{};
    in.frame.canId = 7;
    in.maxTransmitAttempts = 1;
    in.checksums = {0x1abcd, 0x2ff, 0x5, 1, 0xcc, 0x1f};
    WireCanFrameEvent out{};

    Serialize(buffer, in);
    Deserialize(buffer, out);

    EXPECT_EQ(in, out);
    EXPECT_EQ(out.checksums.crc, 0x1abcdu);
    EXPECT_EQ(out.checksums.fcp, 0xccu);
    EXPECT_TRUE(out.checksums.IsValid(SilKit::Experimental::Services::Can::CanChecksumField::Fcp));
}

TEST(Test_CanSerdes, SimCan_CanMessage_with_only_some_valid_checksums)
{
    using namespace SilKit::Services::Can;
    using SilKit::Experimental::Services::Can::CanChecksumField;
    SilKit::Core::MessageBuffer buffer;

    WireCanFrameEvent in{};
    in.frame.canId = 7;
    in.checksums.crc = 0; // a calculated CRC that happens to be 0 is still valid
    in.checksums.validFields = static_cast<uint8_t>(CanChecksumField::Crc);
    WireCanFrameEvent out{};

    Serialize(buffer, in);
    Deserialize(buffer, out);

    EXPECT_EQ(in, out);
    EXPECT_TRUE(out.checksums.IsValid(CanChecksumField::Crc));
    EXPECT_FALSE(out.checksums.IsValid(CanChecksumField::Pcrc));
}

TEST(Test_CanSerdes, SimCan_CanMessage_without_transmit_options_and_checksums_keeps_its_size)
{
    using namespace SilKit::Services::Can;

    WireCanFrameEvent in{};
    in.timestamp = 13ns;
    in.frame.canId = 7;
    in.direction = SilKit::Services::TransmitDirection::TX;

    // The fields as SIL Kit serialized them before maxTransmitAttempts and the checksums were appended
    SilKit::Core::MessageBuffer expected;
    expected << in.timestamp << in.frame.canId << in.frame.flags << in.frame.dlc << in.frame.sdt << in.frame.vcid
             << in.frame.af << in.frame.dataField << in.direction << in.userContext;

    SilKit::Core::MessageBuffer buffer;
    Serialize(buffer, in);

    EXPECT_EQ(buffer.RemainingBytesLeft(), expected.RemainingBytesLeft());
}

TEST(Test_CanSerdes, SimCan_CanMessage_from_sender_without_checksums_has_zero_checksums)
{
    using namespace SilKit::Services::Can;
    SilKit::Core::MessageBuffer buffer;

    // The fields as SIL Kit serialized them before the checksums were appended
    WireCanFrameEvent in{};
    in.frame.canId = 7;
    in.maxTransmitAttempts = 1;
    buffer << in.timestamp << in.frame.canId << in.frame.flags << in.frame.dlc << in.frame.sdt << in.frame.vcid
           << in.frame.af << in.frame.dataField << in.direction << in.userContext << in.maxTransmitAttempts;

    WireCanFrameEvent out{};
    out.checksums.crc = 5;
    Deserialize(buffer, out);

    EXPECT_EQ(out.maxTransmitAttempts, 1u);
    EXPECT_EQ(out.checksums, SilKit::Experimental::Services::Can::CanFrameChecksums{});
}

TEST(Test_CanSerdes, SimCan_CanMessage_from_older_sender_has_no_max_transmit_attempts)
{
    using namespace SilKit::Services::Can;
    SilKit::Core::MessageBuffer buffer;

    // The fields as SIL Kit serialized them before maxTransmitAttempts was appended
    WireCanFrameEvent in{};
    in.timestamp = 13ns;
    in.frame.canId = 7;
    in.direction = SilKit::Services::TransmitDirection::TX;
    in.userContext = (void*)((size_t)0xcafecafe);
    buffer << in.timestamp << in.frame.canId << in.frame.flags << in.frame.dlc << in.frame.sdt << in.frame.vcid
           << in.frame.af << in.frame.dataField << in.direction << in.userContext;

    WireCanFrameEvent out{};
    out.maxTransmitAttempts = 5;
    Deserialize(buffer, out);

    EXPECT_EQ(out.timestamp, in.timestamp);
    EXPECT_EQ(out.frame.canId, in.frame.canId);
    EXPECT_EQ(out.userContext, in.userContext);
    EXPECT_EQ(out.maxTransmitAttempts, 0u);
}

TEST(Test_CanSerdes, SimCan_CanMessage_with_max_transmit_attempts_is_readable_by_older_receiver)
{
    using namespace SilKit::Services::Can;
    SilKit::Core::MessageBuffer buffer;

    WireCanFrameEvent in{};
    in.timestamp = 13ns;
    in.frame.canId = 7;
    in.userContext = (void*)((size_t)0xcafecafe);
    in.maxTransmitAttempts = 1;
    Serialize(buffer, in);

    // Read the fields as SIL Kit read them before maxTransmitAttempts was appended
    WireCanFrameEvent out{};
    buffer >> out.timestamp >> out.frame.canId >> out.frame.flags >> out.frame.dlc >> out.frame.sdt >> out.frame.vcid
        >> out.frame.af >> out.frame.dataField >> out.direction >> out.userContext;

    EXPECT_EQ(out.timestamp, in.timestamp);
    EXPECT_EQ(out.frame.canId, in.frame.canId);
    EXPECT_EQ(out.userContext, in.userContext);
    // maxTransmitAttempts is left unread; the checksum fields are not written as none is valid
    EXPECT_EQ(buffer.RemainingBytesLeft(), sizeof(in.maxTransmitAttempts));
}

TEST(Test_CanSerdes, SimCan_CanErrorFrameRequest)
{
    using namespace SilKit::Services::Can;
    using SilKit::Experimental::Services::Can::CanErrorSide;
    using SilKit::Experimental::Services::Can::CanErrorType;
    SilKit::Core::MessageBuffer buffer;

    WireCanErrorFrameRequest in{{CanErrorType::BitError, CanErrorSide::Tx, 14, 6, 8}, reinterpret_cast<void*>(0x2076)};
    WireCanErrorFrameRequest out{};

    Serialize(buffer, in);
    Deserialize(buffer, out);

    EXPECT_EQ(in, out);
}

TEST(Test_CanSerdes, SimCan_CanErrorFrameTransmitEvent)
{
    using namespace SilKit::Services::Can;
    SilKit::Core::MessageBuffer buffer;

    WireCanErrorFrameTransmitEvent in{17ns, CanTransmitStatus::Transmitted, reinterpret_cast<void*>(0x2076)};
    WireCanErrorFrameTransmitEvent out{};

    Serialize(buffer, in);
    Deserialize(buffer, out);

    EXPECT_EQ(in, out);
}

TEST(Test_CanSerdes, SimCan_CanErrorFrameEvent)
{
    using namespace SilKit::Services::Can;
    SilKit::Core::MessageBuffer buffer;

    std::vector<uint8_t> affectedPayload{'a', 'b', 'c'};
    CanFrame affectedFrame{};
    affectedFrame.canId = 0x7ff;
    affectedFrame.flags = static_cast<CanFrameFlagMask>(CanFrameFlag::Fdf);
    affectedFrame.dlc = 3;
    affectedFrame.dataField = affectedPayload;

    WireCanErrorFrameEvent in{13ns,
                              SilKit::Experimental::Services::Can::CanErrorType::StuffError,
                              SilKit::Services::TransmitDirection::RX,
                              21,
                              6,
                              8,
                              SilKit::Experimental::Services::Can::CanErrorSide::Rx,
                              MakeWireCanFrame(affectedFrame)};
    WireCanErrorFrameEvent out{};

    Serialize(buffer, in);
    Deserialize(buffer, out);

    EXPECT_EQ(in, out);
    EXPECT_EQ(out.errorSide, SilKit::Experimental::Services::Can::CanErrorSide::Rx);
    EXPECT_EQ(ToCanFrame(out.affectedFrame), affectedFrame);

    EXPECT_EQ(in.timestamp, out.timestamp);
    EXPECT_EQ(in.errorType, out.errorType);
    EXPECT_EQ(in.direction, out.direction);
    EXPECT_EQ(in.errorBitPosition, out.errorBitPosition);
    EXPECT_EQ(in.errorBitsDominant, out.errorBitsDominant);
    EXPECT_EQ(in.errorBitsRecessive, out.errorBitsRecessive);
}

TEST(Test_CanSerdes, SimCan_CanErrorCountersChangeEvent)
{
    using namespace SilKit::Services::Can;
    SilKit::Core::MessageBuffer buffer;

    WireCanErrorCountersChangeEvent in{13ns, 136, 1, 128, 0};
    WireCanErrorCountersChangeEvent out{};

    Serialize(buffer, in);
    Deserialize(buffer, out);

    EXPECT_EQ(in.timestamp, out.timestamp);
    EXPECT_EQ(in.transmitErrorCount, out.transmitErrorCount);
    EXPECT_EQ(in.receiveErrorCount, out.receiveErrorCount);
    EXPECT_EQ(in.lastTransmitErrorCount, out.lastTransmitErrorCount);
    EXPECT_EQ(in.lastReceiveErrorCount, out.lastReceiveErrorCount);
}

TEST(Test_CanSerdes, SimCan_CanConfigureTransmitQueue)
{
    using namespace SilKit::Services::Can;
    SilKit::Core::MessageBuffer buffer;

    CanConfigureTransmitQueue in{SilKit::Experimental::Services::Can::CanTransmitQueueMode::Fifo, 32};
    CanConfigureTransmitQueue out{};

    Serialize(buffer, in);
    Deserialize(buffer, out);

    EXPECT_EQ(in.mode, out.mode);
    EXPECT_EQ(in.limit, out.limit);
}
