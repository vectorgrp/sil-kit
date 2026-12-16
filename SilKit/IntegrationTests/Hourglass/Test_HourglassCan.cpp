// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "gtest/gtest.h"
#include "gmock/gmock.h"

#include "silkit/capi/SilKit.h"

#include "silkit/SilKit.hpp"
#include "silkit/detail/impl/ThrowOnError.hpp"
#include "silkit/experimental/services/can/CanControllerExtensions.hpp"

#include "MockCapiTest.hpp"


namespace {

using testing::DoAll;
using testing::SetArgPointee;
using testing::Return;

using namespace SilKit::Services::Can;

MATCHER_P(CanFrameMatcher, controlFrame, "")
{
    *result_listener << "matches can frames of the c-api to the cpp api";

    const CanFrame frame1 = controlFrame;
    const SilKit_CanFrame* frame2 = arg;
    if (frame1.canId != frame2->id || frame1.dlc != frame2->dlc || frame1.dataField.size() != frame2->data.size)
    {
        return false;
    }
    if (frame1.dataField.size() != frame2->data.size)
    {
        return false;
    }
    for (size_t i = 0; i < frame1.dataField.size(); i++)
    {
        if (frame1.dataField[i] != frame2->data.data[i])
        {
            return false;
        }
    }
    if (frame1.sdt != frame2->sdt || frame1.vcid != frame2->vcid || frame1.af != frame2->af)
    {
        return false;
    }
    if (((frame1.flags & static_cast<CanFrameFlagMask>(CanFrameFlag::Ide)) != 0)
        != ((frame2->flags & SilKit_CanFrameFlag_ide) != 0))
    {
        return false;
    }
    if (((frame1.flags & static_cast<CanFrameFlagMask>(CanFrameFlag::Fdf)) != 0)
        != ((frame2->flags & SilKit_CanFrameFlag_fdf) != 0))
    {
        return false;
    }
    if (((frame1.flags & static_cast<CanFrameFlagMask>(CanFrameFlag::Brs)) != 0)
        != ((frame2->flags & SilKit_CanFrameFlag_brs) != 0))
    {
        return false;
    }
    if (((frame1.flags & static_cast<CanFrameFlagMask>(CanFrameFlag::Esi)) != 0)
        != ((frame2->flags & SilKit_CanFrameFlag_esi) != 0))
    {
        return false;
    }
    if (((frame1.flags & static_cast<CanFrameFlagMask>(CanFrameFlag::Rtr)) != 0)
        != ((frame2->flags & SilKit_CanFrameFlag_rtr) != 0))
    {
        return false;
    }
    if (((frame1.flags & static_cast<CanFrameFlagMask>(CanFrameFlag::Xlf)) != 0)
        != ((frame2->flags & SilKit_CanFrameFlag_xlf) != 0))
    {
        return false;
    }
    if (((frame1.flags & static_cast<CanFrameFlagMask>(CanFrameFlag::Sec)) != 0)
        != ((frame2->flags & SilKit_CanFrameFlag_sec) != 0))
    {
        return false;
    }
    return true;
}

class Test_HourglassCan : public SilKitHourglassTests::MockCapiTest
{
public:
    SilKit_CanController* mockCanController{reinterpret_cast<SilKit_CanController*>(uintptr_t(0x12345678))};

    Test_HourglassCan()
    {
        using testing::_;
        ON_CALL(capi, SilKit_CanController_Create(_, _, _, _))
            .WillByDefault(DoAll(SetArgPointee<0>(mockCanController), Return(SilKit_ReturnCode_SUCCESS)));
    }
};

TEST_F(Test_HourglassCan, SilKit_CanController_Create)
{
    SilKit_Participant* participant{(SilKit_Participant*)123456};
    std::string name = "CanController1";
    std::string network = "CanNetwork1";

    EXPECT_CALL(capi, SilKit_CanController_Create(testing::_, participant, testing::StrEq(name.c_str()),
                                                  testing::StrEq(network.c_str())))
        .Times(1);
    SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Impl::Services::Can::CanController canController(participant, name,
                                                                                                  network);
}

TEST_F(Test_HourglassCan, SilKit_CanController_Start)
{
    SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Impl::Services::Can::CanController canController(
        nullptr, "CanController1", "CanNetwork1");

    EXPECT_CALL(capi, SilKit_CanController_Start(mockCanController)).Times(1);
    canController.Start();
}

TEST_F(Test_HourglassCan, SilKit_CanController_Stop)
{
    SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Impl::Services::Can::CanController canController(
        nullptr, "CanController1", "CanNetwork1");

    EXPECT_CALL(capi, SilKit_CanController_Stop(mockCanController)).Times(1);
    canController.Stop();
}

TEST_F(Test_HourglassCan, SilKit_CanController_Reset)
{
    SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Impl::Services::Can::CanController canController(
        nullptr, "CanController1", "CanNetwork1");

    EXPECT_CALL(capi, SilKit_CanController_Reset(mockCanController)).Times(1);
    canController.Reset();
}

TEST_F(Test_HourglassCan, SilKit_CanController_Sleep)
{
    SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Impl::Services::Can::CanController canController(
        nullptr, "CanController1", "CanNetwork1");

    EXPECT_CALL(capi, SilKit_CanController_Sleep(mockCanController)).Times(1);
    canController.Sleep();
}

TEST_F(Test_HourglassCan, SilKit_CanController_SendFrame)
{
    SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Impl::Services::Can::CanController canController(
        nullptr, "CanController1", "CanNetwork1");

    std::vector<uint8_t> payload{5};
    SilKit::Services::Can::CanFrame frame{456, SilKit_CanFrameFlag_ide, 1, 2, 3, 4, payload};
    void* userContext = &frame;
    EXPECT_CALL(capi, SilKit_CanController_SendFrame(mockCanController, CanFrameMatcher(frame), userContext)).Times(1);
    canController.SendFrame(frame, userContext);
}

TEST_F(Test_HourglassCan, SilKit_CanController_SetBaudRate)
{
    SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Impl::Services::Can::CanController canController(
        nullptr, "CanController1", "CanNetwork1");

    EXPECT_CALL(capi, SilKit_CanController_SetBaudRate(mockCanController, 12345, 23456, 34567)).Times(1);
    canController.SetBaudRate(12345, 23456, 34567);
}

TEST_F(Test_HourglassCan, SilKit_CanController_AddFrameTransmitHandler)
{
    SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Impl::Services::Can::CanController canController(
        nullptr, "CanController1", "CanNetwork1");

    EXPECT_CALL(capi, SilKit_CanController_AddFrameTransmitHandler(mockCanController, testing::_, testing::_,
                                                                   SilKit_CanTransmitStatus_Transmitted, testing::_))
        .Times(1);
    canController.AddFrameTransmitHandler(nullptr, static_cast<SilKit::Services::Can::CanTransmitStatusMask>(
                                                       SilKit::Services::Can::CanTransmitStatus::Transmitted));
}

TEST_F(Test_HourglassCan, SilKit_CanController_RemoveFrameTransmitHandler)
{
    SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Impl::Services::Can::CanController canController(
        nullptr, "CanController1", "CanNetwork1");

    SilKit::Util::HandlerId handlerId{(SilKit::Util::HandlerId)1234};
    EXPECT_CALL(capi, SilKit_CanController_RemoveFrameTransmitHandler(mockCanController, 1234)).Times(1);
    canController.RemoveFrameTransmitHandler(handlerId);
}

TEST_F(Test_HourglassCan, SilKit_CanController_AddFrameHandler)
{
    SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Impl::Services::Can::CanController canController(
        nullptr, "CanController1", "CanNetwork1");

    EXPECT_CALL(capi, SilKit_CanController_AddFrameHandler(mockCanController, testing::_, testing::_,
                                                           SilKit_Direction_SendReceive, testing::_))
        .Times(1);
    canController.AddFrameHandler(
        nullptr, static_cast<SilKit::Services::DirectionMask>(SilKit::Services::TransmitDirection::TXRX));
}

TEST_F(Test_HourglassCan, SilKit_CanController_RemoveFrameHandler)
{
    SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Impl::Services::Can::CanController canController(
        nullptr, "CanController1", "CanNetwork1");

    SilKit::Util::HandlerId handlerId{(SilKit::Util::HandlerId)1234};
    EXPECT_CALL(capi, SilKit_CanController_RemoveFrameHandler(mockCanController, 1234)).Times(1);
    canController.RemoveFrameHandler(handlerId);
}

TEST_F(Test_HourglassCan, SilKit_CanController_AddStateChangeHandler)
{
    SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Impl::Services::Can::CanController canController(
        nullptr, "CanController1", "CanNetwork1");

    EXPECT_CALL(capi, SilKit_CanController_AddStateChangeHandler(mockCanController, testing::_, testing::_, testing::_))
        .Times(1);
    canController.AddStateChangeHandler(nullptr);
}

TEST_F(Test_HourglassCan, SilKit_CanController_RemoveStateChangeHandler)
{
    SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Impl::Services::Can::CanController canController(
        nullptr, "CanController1", "CanNetwork1");

    SilKit::Util::HandlerId handlerId{(SilKit::Util::HandlerId)1234};
    EXPECT_CALL(capi, SilKit_CanController_RemoveStateChangeHandler(mockCanController, 1234)).Times(1);
    canController.RemoveStateChangeHandler(handlerId);
}

TEST_F(Test_HourglassCan, SilKit_CanController_AddErrorStateChangeHandler)
{
    SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Impl::Services::Can::CanController canController(
        nullptr, "CanController1", "CanNetwork1");

    EXPECT_CALL(capi,
                SilKit_CanController_AddErrorStateChangeHandler(mockCanController, testing::_, testing::_, testing::_))
        .Times(1);
    canController.AddErrorStateChangeHandler(nullptr);
}

TEST_F(Test_HourglassCan, SilKit_CanController_RemoveErrorStateChangeHandler)
{
    SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Impl::Services::Can::CanController canController(
        nullptr, "CanController1", "CanNetwork1");

    SilKit::Util::HandlerId handlerId{(SilKit::Util::HandlerId)1234};
    EXPECT_CALL(capi, SilKit_CanController_RemoveErrorStateChangeHandler(mockCanController, 1234)).Times(1);
    canController.RemoveErrorStateChangeHandler(handlerId);
}

MATCHER_P(CanTransmitOptionsMatcher, maxTransmitAttempts, "")
{
    const SilKit_Experimental_CanTransmitOptions* options = arg;
    return options != nullptr
           && SK_ID_GET_DATATYPE(options->structHeader.version) == SilKit_Experimental_CanTransmitOptions_DATATYPE_ID
           && options->maxTransmitAttempts == static_cast<uint32_t>(maxTransmitAttempts);
}

MATCHER_P2(CanTransmitQueueConfigurationMatcher, mode, limit, "")
{
    const SilKit_Experimental_CanTransmitQueueConfiguration* configuration = arg;
    return configuration != nullptr && configuration->mode == mode
           && configuration->limit == static_cast<uint32_t>(limit);
}

TEST_F(Test_HourglassCan, SilKit_Experimental_CanController_SendFrameWithOptions)
{
    SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Impl::Services::Can::CanController canController(
        nullptr, "CanController1", "CanNetwork1");

    std::vector<uint8_t> payload{5};
    SilKit::Services::Can::CanFrame frame{456, SilKit_CanFrameFlag_ide, 1, 2, 3, 4, payload};
    void* userContext = &frame;
    SilKit::Experimental::Services::Can::CanTransmitOptions options{};
    options.maxTransmitAttempts = 1;

    EXPECT_CALL(capi, SilKit_Experimental_CanController_SendFrameWithOptions(mockCanController, CanFrameMatcher(frame),
                                                                             CanTransmitOptionsMatcher(1), userContext))
        .Times(1);
    SilKit::Experimental::Services::Can::SendFrame(&canController, frame, options, userContext);
}

TEST_F(Test_HourglassCan, SilKit_Experimental_CanController_SetTransmitQueueConfiguration)
{
    SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Impl::Services::Can::CanController canController(
        nullptr, "CanController1", "CanNetwork1");

    SilKit::Experimental::Services::Can::CanTransmitQueueConfiguration configuration{};
    configuration.mode = SilKit::Experimental::Services::Can::CanTransmitQueueMode::Fifo;
    configuration.limit = 5;

    EXPECT_CALL(capi, SilKit_Experimental_CanController_SetTransmitQueueConfiguration(
                          mockCanController,
                          CanTransmitQueueConfigurationMatcher(SilKit_Experimental_CanTransmitQueueMode_Fifo, 5)))
        .Times(1);
    SilKit::Experimental::Services::Can::SetTransmitQueueConfiguration(&canController, configuration);
}

MATCHER_P5(CanErrorFrameRequestMatcher, errorType, errorSide, bitPosition, dominant, recessive, "")
{
    return arg != nullptr && arg->errorType == errorType && arg->errorSide == errorSide
           && arg->errorBitPosition == bitPosition && arg->errorBitsDominant == dominant
           && arg->errorBitsRecessive == recessive;
}

TEST_F(Test_HourglassCan, SilKit_Experimental_CanController_SendErrorFrame)
{
    using namespace SilKit::Experimental::Services::Can;
    SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Impl::Services::Can::CanController canController(
        nullptr, "CanController1", "CanNetwork1");

    auto* userContext = reinterpret_cast<void*>(0x2076);
    EXPECT_CALL(capi, SilKit_Experimental_CanController_SendErrorFrame(
                          mockCanController,
                          CanErrorFrameRequestMatcher(SilKit_Experimental_CanErrorType_CrcError,
                                                      SilKit_Experimental_CanErrorSide_Rx, 40, 6, 8),
                          userContext))
        .Times(1);
    SendErrorFrame(&canController, CanErrorFrameRequest{CanErrorType::CrcError, CanErrorSide::Rx, 40, 6, 8},
                   userContext);

    // The defaults request an error frame without details
    EXPECT_CALL(capi, SilKit_Experimental_CanController_SendErrorFrame(
                          mockCanController,
                          CanErrorFrameRequestMatcher(SilKit_Experimental_CanErrorType_Undefined,
                                                      SilKit_Experimental_CanErrorSide_Undefined, 0, 0, 0),
                          nullptr))
        .Times(1);
    SendErrorFrame(&canController);
}

TEST_F(Test_HourglassCan, SilKit_Experimental_CanController_AddRemoveFrameWithChecksumsHandler)
{
    SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Impl::Services::Can::CanController canController(
        nullptr, "CanController1", "CanNetwork1");

    EXPECT_CALL(capi, SilKit_Experimental_CanController_AddFrameWithChecksumsHandler(
                          mockCanController, testing::_, testing::_, SilKit_Direction_SendReceive, testing::_))
        .WillOnce(DoAll(SetArgPointee<4>(SilKit_HandlerId{2077}), Return(SilKit_ReturnCode_SUCCESS)));
    const auto handlerId = SilKit::Experimental::Services::Can::AddFrameWithChecksumsHandler(
        &canController, [](auto*, const auto&) {}, SilKit_Direction_SendReceive);

    EXPECT_CALL(capi, SilKit_Experimental_CanController_RemoveFrameWithChecksumsHandler(mockCanController, 2077))
        .Times(1);
    SilKit::Experimental::Services::Can::RemoveFrameWithChecksumsHandler(&canController, handlerId);

    // Like AddFrameHandler, the default direction mask is RX
    EXPECT_CALL(capi, SilKit_Experimental_CanController_AddFrameWithChecksumsHandler(
                          mockCanController, testing::_, testing::_, SilKit_Direction_Receive, testing::_))
        .WillOnce(DoAll(SetArgPointee<4>(SilKit_HandlerId{2078}), Return(SilKit_ReturnCode_SUCCESS)));
    SilKit::Experimental::Services::Can::AddFrameWithChecksumsHandler(&canController, [](auto*, const auto&) {});
}

TEST_F(Test_HourglassCan, SilKit_Experimental_CanController_GetErrorCounters)
{
    SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Impl::Services::Can::CanController canController(
        nullptr, "CanController1", "CanNetwork1");

    EXPECT_CALL(capi, SilKit_Experimental_CanController_GetErrorCounters(mockCanController, testing::_, testing::_))
        .WillOnce(DoAll(SetArgPointee<1>(136u), SetArgPointee<2>(1u), Return(SilKit_ReturnCode_SUCCESS)));
    const auto errorCounters = SilKit::Experimental::Services::Can::GetErrorCounters(&canController);
    EXPECT_EQ(errorCounters.transmitErrorCount, 136u);
    EXPECT_EQ(errorCounters.receiveErrorCount, 1u);
}

TEST_F(Test_HourglassCan, SilKit_Experimental_CanController_AddRemoveErrorFrameTransmitHandler)
{
    SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Impl::Services::Can::CanController canController(
        nullptr, "CanController1", "CanNetwork1");

    EXPECT_CALL(capi, SilKit_Experimental_CanController_AddErrorFrameTransmitHandler(mockCanController, testing::_,
                                                                                     testing::_, testing::_))
        .WillOnce(DoAll(SetArgPointee<3>(SilKit_HandlerId{2076}), Return(SilKit_ReturnCode_SUCCESS)));
    const auto handlerId =
        SilKit::Experimental::Services::Can::AddErrorFrameTransmitHandler(&canController, [](auto*, const auto&) {});

    EXPECT_CALL(capi, SilKit_Experimental_CanController_RemoveErrorFrameTransmitHandler(mockCanController, 2076))
        .Times(1);
    SilKit::Experimental::Services::Can::RemoveErrorFrameTransmitHandler(&canController, handlerId);
}

TEST_F(Test_HourglassCan, SilKit_Experimental_CanController_AddRemoveErrorFrameHandler)
{
    SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Impl::Services::Can::CanController canController(
        nullptr, "CanController1", "CanNetwork1");

    EXPECT_CALL(capi, SilKit_Experimental_CanController_AddErrorFrameHandler(mockCanController, testing::_, testing::_,
                                                                             testing::_))
        .WillOnce(DoAll(SetArgPointee<3>(SilKit_HandlerId{1234}), Return(SilKit_ReturnCode_SUCCESS)));
    const auto handlerId =
        SilKit::Experimental::Services::Can::AddErrorFrameHandler(&canController, [](auto*, const auto&) {});

    EXPECT_CALL(capi, SilKit_Experimental_CanController_RemoveErrorFrameHandler(mockCanController, 1234)).Times(1);
    SilKit::Experimental::Services::Can::RemoveErrorFrameHandler(&canController, handlerId);
}

TEST_F(Test_HourglassCan, SilKit_Experimental_CanController_AddRemoveErrorCountersChangeHandler)
{
    SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Impl::Services::Can::CanController canController(
        nullptr, "CanController1", "CanNetwork1");

    EXPECT_CALL(capi, SilKit_Experimental_CanController_AddErrorCountersChangeHandler(mockCanController, testing::_,
                                                                                      testing::_, testing::_))
        .WillOnce(DoAll(SetArgPointee<3>(SilKit_HandlerId{4321}), Return(SilKit_ReturnCode_SUCCESS)));
    const auto handlerId =
        SilKit::Experimental::Services::Can::AddErrorCountersChangeHandler(&canController, [](auto*, const auto&) {});

    EXPECT_CALL(capi, SilKit_Experimental_CanController_RemoveErrorCountersChangeHandler(mockCanController, 4321))
        .Times(1);
    SilKit::Experimental::Services::Can::RemoveErrorCountersChangeHandler(&canController, handlerId);
}
} //namespace
