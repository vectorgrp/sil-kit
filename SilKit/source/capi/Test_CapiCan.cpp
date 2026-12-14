// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "gtest/gtest.h"
#include "gmock/gmock.h"
#include "silkit/capi/SilKit.h"
#include "silkit/services/can/all.hpp"
#include "core/mock/participant/MockParticipant.hpp"
#include "services/can/ICanControllerExtensions.hpp"
#include "services/can/CanDatatypesUtils.hpp"

namespace {
using namespace SilKit::Services::Can;
using SilKit::Core::Tests::DummyParticipant;

MATCHER_P(CanFrameMatcher, controlFrame, "")
{
    *result_listener << "matches can frames of the c-api to the cpp api";
    const SilKit_CanFrame& frame2 = controlFrame;
    const CanFrame& frame1 = arg;
    if (frame1.canId != frame2.id || frame1.dlc != frame2.dlc || frame1.dataField.size() != frame2.data.size)
    {
        return false;
    }
    for (size_t i = 0; i < frame1.dataField.size(); i++)
    {
        if (frame1.dataField[i] != frame2.data.data[i])
        {
            return false;
        }
    }
    if (frame1.sdt != frame2.sdt || frame1.vcid != frame2.vcid || frame1.af != frame2.af)
    {
        return false;
    }
    if (((frame1.flags & static_cast<CanFrameFlagMask>(CanFrameFlag::Ide)) != 0)
        != ((frame2.flags & SilKit_CanFrameFlag_ide) != 0))
    {
        return false;
    }
    if (((frame1.flags & static_cast<CanFrameFlagMask>(CanFrameFlag::Fdf)) != 0)
        != ((frame2.flags & SilKit_CanFrameFlag_fdf) != 0))
    {
        return false;
    }
    if (((frame1.flags & static_cast<CanFrameFlagMask>(CanFrameFlag::Brs)) != 0)
        != ((frame2.flags & SilKit_CanFrameFlag_brs) != 0))
    {
        return false;
    }
    if (((frame1.flags & static_cast<CanFrameFlagMask>(CanFrameFlag::Esi)) != 0)
        != ((frame2.flags & SilKit_CanFrameFlag_esi) != 0))
    {
        return false;
    }
    if (((frame1.flags & static_cast<CanFrameFlagMask>(CanFrameFlag::Rtr)) != 0)
        != ((frame2.flags & SilKit_CanFrameFlag_rtr) != 0))
    {
        return false;
    }
    if (((frame1.flags & static_cast<CanFrameFlagMask>(CanFrameFlag::Xlf)) != 0)
        != ((frame2.flags & SilKit_CanFrameFlag_xlf) != 0))
    {
        return false;
    }
    if (((frame1.flags & static_cast<CanFrameFlagMask>(CanFrameFlag::Sec)) != 0)
        != ((frame2.flags & SilKit_CanFrameFlag_sec) != 0))
    {
        return false;
    }
    return true;
}

class MockCanController : public SilKit::Services::Can::ICanController
{
public:
    MOCK_METHOD(void, SetBaudRate, (uint32_t rate, uint32_t fdRate, uint32_t xlRate), (override));
    MOCK_METHOD(void, Reset, (), (override));
    MOCK_METHOD(void, Start, (), (override));
    MOCK_METHOD(void, Stop, (), (override));
    MOCK_METHOD(void, Sleep, (), (override));
    MOCK_METHOD(void, SendFrame, (const CanFrame&, void*), (override));
    MOCK_METHOD(SilKit::Services::HandlerId, AddFrameHandler, (FrameHandler, SilKit::Services::DirectionMask),
                (override));
    MOCK_METHOD(void, RemoveFrameHandler, (SilKit::Services::HandlerId), (override));
    MOCK_METHOD(SilKit::Services::HandlerId, AddStateChangeHandler, (StateChangeHandler), (override));
    MOCK_METHOD(void, RemoveStateChangeHandler, (SilKit::Services::HandlerId), (override));
    MOCK_METHOD(SilKit::Services::HandlerId, AddErrorStateChangeHandler, (ErrorStateChangeHandler), (override));
    MOCK_METHOD(void, RemoveErrorStateChangeHandler, (SilKit::Services::HandlerId), (override));
    MOCK_METHOD(SilKit::Services::HandlerId, AddFrameTransmitHandler, (FrameTransmitHandler, CanTransmitStatusMask),
                (override));
    MOCK_METHOD(void, RemoveFrameTransmitHandler, (SilKit::Services::HandlerId), (override));
};

void SilKitCALL FrameTransmitHandler(void* /*context*/, SilKit_CanController* /*controller*/,
                                     SilKit_CanFrameTransmitEvent* /*ack*/)
{
}

void SilKitCALL FrameHandler(void* /*context*/, SilKit_CanController* /*controller*/,
                             SilKit_CanFrameEvent* /*metaData*/)
{
}

void SilKitCALL StateChangeHandler(void* /*context*/, SilKit_CanController* /*controller*/,
                                   SilKit_CanStateChangeEvent* /*state*/)
{
}

void SilKitCALL ErrorStateChangeHandler(void* /*context*/, SilKit_CanController* /*controller*/,
                                        SilKit_CanErrorStateChangeEvent* /*state*/)
{
}

class MockParticipant : public DummyParticipant
{
public:
    MOCK_METHOD2(CreateCanController, SilKit::Services::Can::ICanController*(const std::string& /*canonicalName*/,
                                                                             const std::string& /*networkName*/));
};

class MockCanControllerWithExtensions
    : public MockCanController
    , public SilKit::Services::Can::ICanControllerExtensions
{
public:
    using MockCanController::SendFrame;

    MOCK_METHOD(SilKit::Services::HandlerId, AddErrorFrameHandler,
                (SilKit::Experimental::Services::Can::CanErrorFrameHandler), (override));
    MOCK_METHOD(void, RemoveErrorFrameHandler, (SilKit::Services::HandlerId), (override));
    MOCK_METHOD(SilKit::Services::HandlerId, AddErrorCountersChangeHandler,
                (SilKit::Experimental::Services::Can::CanErrorCountersChangeHandler), (override));
    MOCK_METHOD(void, RemoveErrorCountersChangeHandler, (SilKit::Services::HandlerId), (override));
    MOCK_METHOD(void, SendFrame,
                (const CanFrame&, const SilKit::Experimental::Services::Can::CanTransmitOptions&, void*), (override));
    MOCK_METHOD(void, SetTransmitQueueConfiguration,
                (const SilKit::Experimental::Services::Can::CanTransmitQueueConfiguration&), (override));
    MOCK_METHOD(SilKit::Experimental::Services::Can::CanErrorCounters, GetErrorCounters, (), (const, override));
    MOCK_METHOD(void, SendErrorFrame, (const SilKit::Experimental::Services::Can::CanErrorFrameRequest&, void*),
                (override));
    MOCK_METHOD(SilKit::Services::HandlerId, AddErrorFrameTransmitHandler,
                (SilKit::Experimental::Services::Can::CanErrorFrameTransmitHandler), (override));
    MOCK_METHOD(void, RemoveErrorFrameTransmitHandler, (SilKit::Services::HandlerId), (override));
    MOCK_METHOD(SilKit::Services::HandlerId, AddFrameWithChecksumsHandler,
                (SilKit::Experimental::Services::Can::CanFrameWithChecksumsHandler, SilKit::Services::DirectionMask),
                (override));
    MOCK_METHOD(void, RemoveFrameWithChecksumsHandler, (SilKit::Services::HandlerId), (override));

    auto AsCapi() -> SilKit_CanController*
    {
        return reinterpret_cast<SilKit_CanController*>(static_cast<ICanController*>(this));
    }
};

class Test_CapiCan : public testing::Test
{
public:
    MockCanController mockController;
    Test_CapiCan() {}
};

TEST_F(Test_CapiCan, can_controller_function_mapping)
{
    using SilKit::Util::HandlerId;

    SilKit_ReturnCode returnCode;
    MockParticipant mockParticipant;
    SilKit_HandlerId handlerId;

    EXPECT_CALL(mockParticipant, CreateCanController("ControllerName", "NetworkName")).Times(testing::Exactly(1));
    SilKit_CanController* testParam;
    returnCode =
        SilKit_CanController_Create(&testParam, (SilKit_Participant*)&mockParticipant, "ControllerName", "NetworkName");
    EXPECT_EQ(returnCode, SilKit_ReturnCode_SUCCESS);

    EXPECT_CALL(mockController, SetBaudRate(123, 456, 789)).Times(testing::Exactly(1));
    returnCode = SilKit_CanController_SetBaudRate((SilKit_CanController*)&mockController, 123, 456, 789);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_SUCCESS);

    EXPECT_CALL(mockController, Start()).Times(testing::Exactly(1));
    returnCode = SilKit_CanController_Start((SilKit_CanController*)&mockController);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_SUCCESS);

    EXPECT_CALL(mockController, Stop()).Times(testing::Exactly(1));
    returnCode = SilKit_CanController_Stop((SilKit_CanController*)&mockController);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_SUCCESS);

    EXPECT_CALL(mockController, Sleep()).Times(testing::Exactly(1));
    returnCode = SilKit_CanController_Sleep((SilKit_CanController*)&mockController);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_SUCCESS);

    EXPECT_CALL(mockController, SendFrame(testing::_, testing::_)).Times(testing::Exactly(1));
    SilKit_CanFrame cf{};
    SilKit_Struct_Init(SilKit_CanFrame, cf);
    cf.id = 1;
    returnCode = SilKit_CanController_SendFrame((SilKit_CanController*)&mockController, &cf, NULL);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_SUCCESS);

    EXPECT_CALL(mockController, AddFrameHandler(testing::_, testing::_)).Times(testing::Exactly(1));
    returnCode = SilKit_CanController_AddFrameHandler((SilKit_CanController*)&mockController, NULL, &FrameHandler,
                                                      SilKit_Direction_SendReceive, &handlerId);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_SUCCESS);

    EXPECT_CALL(mockController, RemoveFrameHandler(static_cast<HandlerId>(0))).Times(testing::Exactly(1));
    returnCode = SilKit_CanController_RemoveFrameHandler((SilKit_CanController*)&mockController, 0);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_SUCCESS);

    EXPECT_CALL(mockController, AddStateChangeHandler(testing::_)).Times(testing::Exactly(1));
    returnCode = SilKit_CanController_AddStateChangeHandler((SilKit_CanController*)&mockController, NULL,
                                                            &StateChangeHandler, &handlerId);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_SUCCESS);

    EXPECT_CALL(mockController, RemoveStateChangeHandler(static_cast<HandlerId>(0))).Times(testing::Exactly(1));
    returnCode = SilKit_CanController_RemoveStateChangeHandler((SilKit_CanController*)&mockController, 0);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_SUCCESS);

    EXPECT_CALL(mockController, AddErrorStateChangeHandler(testing::_)).Times(testing::Exactly(1));
    returnCode = SilKit_CanController_AddErrorStateChangeHandler((SilKit_CanController*)&mockController, NULL,
                                                                 &ErrorStateChangeHandler, &handlerId);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_SUCCESS);

    EXPECT_CALL(mockController, RemoveErrorStateChangeHandler(static_cast<HandlerId>(0))).Times(testing::Exactly(1));
    returnCode = SilKit_CanController_RemoveErrorStateChangeHandler((SilKit_CanController*)&mockController, 0);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_SUCCESS);

    EXPECT_CALL(mockController, AddFrameTransmitHandler(testing::_, testing::_)).Times(testing::Exactly(1));
    returnCode = SilKit_CanController_AddFrameTransmitHandler((SilKit_CanController*)&mockController, NULL,
                                                              &FrameTransmitHandler,
                                                              SilKit_CanTransmitStatus_Transmitted, &handlerId);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_SUCCESS);

    EXPECT_CALL(mockController, RemoveFrameTransmitHandler(static_cast<HandlerId>(0))).Times(testing::Exactly(1));
    returnCode = SilKit_CanController_RemoveFrameTransmitHandler((SilKit_CanController*)&mockController, 0);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_SUCCESS);
}

TEST_F(Test_CapiCan, can_controller_send_frame_no_flags)
{
    SilKit_ReturnCode returnCode;

    SilKit_CanFrame cf1{};
    SilKit_Struct_Init(SilKit_CanFrame, cf1);
    cf1.id = 1;
    cf1.data = {0, 0};
    cf1.dlc = 1;
    cf1.flags = 0;
    EXPECT_CALL(mockController, SendFrame(CanFrameMatcher(cf1), testing::_)).Times(testing::Exactly(1));
    returnCode = SilKit_CanController_SendFrame((SilKit_CanController*)&mockController, &cf1, NULL);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_SUCCESS);
}

TEST_F(Test_CapiCan, can_controller_send_frame_flags1)
{
    SilKit_ReturnCode returnCode;

    SilKit_CanFrame cf1{};
    SilKit_Struct_Init(SilKit_CanFrame, cf1);
    cf1.id = 1;
    cf1.data = {0, 0};
    cf1.dlc = 1;
    cf1.flags = SilKit_CanFrameFlag_ide | SilKit_CanFrameFlag_rtr | SilKit_CanFrameFlag_esi;
    EXPECT_CALL(mockController, SendFrame(CanFrameMatcher(cf1), testing::_)).Times(testing::Exactly(1));
    returnCode = SilKit_CanController_SendFrame((SilKit_CanController*)&mockController, &cf1, NULL);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_SUCCESS);
}

TEST_F(Test_CapiCan, can_controller_send_frame_flags2)
{
    SilKit_ReturnCode returnCode;

    SilKit_CanFrame cf1{};
    SilKit_Struct_Init(SilKit_CanFrame, cf1);
    cf1.id = 1;
    cf1.data = {0, 0};
    cf1.dlc = 1;
    cf1.flags = SilKit_CanFrameFlag_fdf | SilKit_CanFrameFlag_brs;
    EXPECT_CALL(mockController, SendFrame(CanFrameMatcher(cf1), testing::_)).Times(testing::Exactly(1));
    returnCode = SilKit_CanController_SendFrame((SilKit_CanController*)&mockController, &cf1, NULL);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_SUCCESS);
}


TEST_F(Test_CapiCan, can_controller_nullpointer_params)
{
    SilKit_ReturnCode returnCode;
    SilKit_HandlerId handlerId;

    returnCode = SilKit_CanController_SetBaudRate(nullptr, 123, 456, 789);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);

    returnCode = SilKit_CanController_Start(nullptr);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);

    returnCode = SilKit_CanController_Stop(nullptr);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);

    returnCode = SilKit_CanController_Sleep(nullptr);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);

    SilKit_CanFrame cf{};
    SilKit_Struct_Init(SilKit_CanFrame, cf);
    cf.id = 1;
    returnCode = SilKit_CanController_SendFrame(nullptr, &cf, NULL);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
    returnCode = SilKit_CanController_SendFrame((SilKit_CanController*)&mockController, nullptr, NULL);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);


    returnCode =
        SilKit_CanController_AddFrameHandler(nullptr, NULL, &FrameHandler, SilKit_Direction_SendReceive, &handlerId);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
    returnCode = SilKit_CanController_AddFrameHandler((SilKit_CanController*)&mockController, NULL, nullptr,
                                                      SilKit_Direction_SendReceive, &handlerId);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
    returnCode = SilKit_CanController_AddFrameHandler((SilKit_CanController*)&mockController, NULL, &FrameHandler,
                                                      SilKit_Direction_SendReceive, nullptr);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);


    returnCode = SilKit_CanController_AddStateChangeHandler(nullptr, NULL, &StateChangeHandler, &handlerId);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
    returnCode =
        SilKit_CanController_AddStateChangeHandler((SilKit_CanController*)&mockController, NULL, nullptr, &handlerId);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
    returnCode = SilKit_CanController_AddStateChangeHandler((SilKit_CanController*)&mockController, NULL,
                                                            &StateChangeHandler, nullptr);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);


    returnCode = SilKit_CanController_AddErrorStateChangeHandler(nullptr, NULL, &ErrorStateChangeHandler, &handlerId);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
    returnCode = SilKit_CanController_AddErrorStateChangeHandler((SilKit_CanController*)&mockController, NULL, nullptr,
                                                                 &handlerId);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
    returnCode = SilKit_CanController_AddErrorStateChangeHandler((SilKit_CanController*)&mockController, NULL,
                                                                 &ErrorStateChangeHandler, nullptr);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);


    returnCode = SilKit_CanController_AddFrameTransmitHandler(nullptr, NULL, &FrameTransmitHandler,
                                                              SilKit_CanTransmitStatus_Canceled, &handlerId);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
    returnCode = SilKit_CanController_AddFrameTransmitHandler((SilKit_CanController*)&mockController, NULL, nullptr,
                                                              SilKit_CanTransmitStatus_Canceled, &handlerId);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
    returnCode =
        SilKit_CanController_AddFrameTransmitHandler((SilKit_CanController*)&mockController, NULL,
                                                     &FrameTransmitHandler, SilKit_CanTransmitStatus_Canceled, nullptr);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);


    returnCode = SilKit_CanController_RemoveFrameHandler(nullptr, handlerId);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
    returnCode = SilKit_CanController_RemoveFrameTransmitHandler(nullptr, handlerId);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
    returnCode = SilKit_CanController_RemoveStateChangeHandler(nullptr, handlerId);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
    returnCode = SilKit_CanController_RemoveErrorStateChangeHandler(nullptr, handlerId);
    EXPECT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
}

TEST_F(Test_CapiCan, send_with_invalud_struct_header)
{
    SilKit_CanFrame cf{}; // we do not call SilKit_Struct_Init(SilKit_CanFrame, cf) here
    cf.id = 1;
    auto returnCode = SilKit_CanController_SendFrame((SilKit_CanController*)&mockController, &cf, nullptr);
    ASSERT_EQ(returnCode, SilKit_ReturnCode_BADPARAMETER);
}

TEST_F(Test_CapiCan, can_controller_send_frame_with_options)
{
    MockCanControllerWithExtensions controller;

    SilKit_CanFrame cf{};
    SilKit_Struct_Init(SilKit_CanFrame, cf);
    cf.id = 0x12;
    cf.dlc = 0;

    SilKit_Experimental_CanTransmitOptions options;
    SilKit_Struct_Init(SilKit_Experimental_CanTransmitOptions, options);
    options.maxTransmitAttempts = 1;

    EXPECT_CALL(
        controller,
        SendFrame(CanFrameMatcher(cf),
                  testing::Field(&SilKit::Experimental::Services::Can::CanTransmitOptions::maxTransmitAttempts, 1u),
                  (void*)7))
        .Times(1);
    EXPECT_EQ(SilKit_Experimental_CanController_SendFrameWithOptions(controller.AsCapi(), &cf, &options, (void*)7),
              SilKit_ReturnCode_SUCCESS);
}

TEST_F(Test_CapiCan, can_controller_set_transmit_queue_configuration)
{
    using SilKit::Experimental::Services::Can::CanTransmitQueueConfiguration;
    using SilKit::Experimental::Services::Can::CanTransmitQueueMode;

    MockCanControllerWithExtensions controller;

    SilKit_Experimental_CanTransmitQueueConfiguration configuration;
    SilKit_Struct_Init(SilKit_Experimental_CanTransmitQueueConfiguration, configuration);
    configuration.mode = SilKit_Experimental_CanTransmitQueueMode_Fifo;
    configuration.limit = 5;

    EXPECT_CALL(controller, SetTransmitQueueConfiguration(testing::AllOf(
                                testing::Field(&CanTransmitQueueConfiguration::mode, CanTransmitQueueMode::Fifo),
                                testing::Field(&CanTransmitQueueConfiguration::limit, 5u))))
        .Times(1);
    EXPECT_EQ(SilKit_Experimental_CanController_SetTransmitQueueConfiguration(controller.AsCapi(), &configuration),
              SilKit_ReturnCode_SUCCESS);
}

TEST_F(Test_CapiCan, can_controller_send_error_frame)
{
    using namespace SilKit::Experimental::Services::Can;

    MockCanControllerWithExtensions controller;

    SilKit_Experimental_CanErrorFrameRequest errorFrame;
    SilKit_Struct_Init(SilKit_Experimental_CanErrorFrameRequest, errorFrame);
    errorFrame.errorType = SilKit_Experimental_CanErrorType_FormError;
    errorFrame.errorSide = SilKit_Experimental_CanErrorSide_Rx;
    errorFrame.errorBitPosition = 12;
    errorFrame.errorBitsDominant = 6;
    errorFrame.errorBitsRecessive = 8;

    CanErrorFrameRequest expected{CanErrorType::FormError, CanErrorSide::Rx, 12, 6, 8};
    auto* userContext = reinterpret_cast<void*>(0x2076);
    EXPECT_CALL(controller, SendErrorFrame(expected, userContext)).Times(1);
    EXPECT_EQ(SilKit_Experimental_CanController_SendErrorFrame(controller.AsCapi(), &errorFrame, userContext),
              SilKit_ReturnCode_SUCCESS);

    EXPECT_EQ(SilKit_Experimental_CanController_SendErrorFrame(nullptr, &errorFrame, nullptr),
              SilKit_ReturnCode_BADPARAMETER);
    EXPECT_EQ(SilKit_Experimental_CanController_SendErrorFrame(controller.AsCapi(), nullptr, nullptr),
              SilKit_ReturnCode_BADPARAMETER);
}

struct ReceivedFrameWithChecksums
{
    SilKit_Experimental_CanFrameEventWithChecksums event{};
    // The frame event is only valid during the callback
    SilKit_CanFrameEvent frameEvent{};
    SilKit_CanFrame frame{};
    std::vector<uint8_t> data;
};

void SilKitCALL FrameWithChecksumsHandler(void* context, SilKit_CanController* /*controller*/,
                                          SilKit_Experimental_CanFrameEventWithChecksums* event)
{
    auto received = static_cast<ReceivedFrameWithChecksums*>(context);
    received->event = *event;
    received->event.frameEvent = nullptr;
    received->frameEvent = *event->frameEvent;
    received->frame = *event->frameEvent->frame;
    received->data.assign(event->frameEvent->frame->data.data,
                          event->frameEvent->frame->data.data + event->frameEvent->frame->data.size);
}

TEST_F(Test_CapiCan, can_controller_frame_with_checksums_handler)
{
    using namespace SilKit::Experimental::Services::Can;
    using namespace std::chrono_literals;

    MockCanControllerWithExtensions controller;
    ReceivedFrameWithChecksums received;

    CanFrameWithChecksumsHandler cppHandler;
    EXPECT_CALL(controller,
                AddFrameWithChecksumsHandler(testing::_, SilKit::Services::DirectionMask{SilKit_Direction_SendReceive}))
        .WillOnce(testing::DoAll(testing::SaveArg<0>(&cppHandler), testing::Return(SilKit::Services::HandlerId{8})));

    SilKit_HandlerId handlerId{};
    EXPECT_EQ(SilKit_Experimental_CanController_AddFrameWithChecksumsHandler(
                  controller.AsCapi(), &received, &FrameWithChecksumsHandler, SilKit_Direction_SendReceive, &handlerId),
              SilKit_ReturnCode_SUCCESS);
    EXPECT_EQ(handlerId, SilKit_HandlerId{8});

    ASSERT_TRUE(cppHandler);
    std::vector<uint8_t> payload{1, 2, 3};
    CanFrameEventWithChecksums cppEvent{};
    cppEvent.frameEvent.timestamp = 11ns;
    cppEvent.frameEvent.frame.canId = 0x123;
    cppEvent.frameEvent.frame.dlc = 3;
    cppEvent.frameEvent.frame.dataField = payload;
    cppEvent.frameEvent.direction = SilKit::Services::TransmitDirection::RX;
    cppEvent.checksums = {0x1abcd, 0x2ff, 0x5, 1, 0xcc, 0x1f};
    cppHandler(&controller, cppEvent);

    EXPECT_EQ(received.frameEvent.timestamp, 11u);
    EXPECT_EQ(received.frameEvent.direction, SilKit_Direction_Receive);
    EXPECT_EQ(received.frame.id, 0x123u);
    EXPECT_EQ(received.data, payload);
    EXPECT_EQ(received.event.crc, 0x1abcdu);
    EXPECT_EQ(received.event.pcrc, 0x2ffu);
    EXPECT_EQ(received.event.sbc, 0x5u);
    EXPECT_EQ(received.event.sbcParity, 1u);
    EXPECT_EQ(received.event.fcp, 0xccu);
    EXPECT_EQ(received.event.validFields, 0x1fu);

    EXPECT_CALL(controller, RemoveFrameWithChecksumsHandler(SilKit::Services::HandlerId{8})).Times(1);
    EXPECT_EQ(SilKit_Experimental_CanController_RemoveFrameWithChecksumsHandler(controller.AsCapi(), handlerId),
              SilKit_ReturnCode_SUCCESS);

    EXPECT_EQ(SilKit_Experimental_CanController_AddFrameWithChecksumsHandler(controller.AsCapi(), nullptr, nullptr,
                                                                             SilKit_Direction_Receive, &handlerId),
              SilKit_ReturnCode_BADPARAMETER);
    EXPECT_EQ(SilKit_Experimental_CanController_RemoveFrameWithChecksumsHandler(nullptr, 0),
              SilKit_ReturnCode_BADPARAMETER);
}

struct ReceivedErrorFrameTransmitEvent
{
    SilKit_Experimental_CanErrorFrameTransmitEvent event{};
    SilKit_CanController* controller{nullptr};
};

void SilKitCALL ErrorFrameTransmitHandler(void* context, SilKit_CanController* controller,
                                          SilKit_Experimental_CanErrorFrameTransmitEvent* event)
{
    auto received = static_cast<ReceivedErrorFrameTransmitEvent*>(context);
    received->event = *event;
    received->controller = controller;
}

TEST_F(Test_CapiCan, can_controller_error_frame_transmit_handler)
{
    using namespace SilKit::Experimental::Services::Can;
    using namespace std::chrono_literals;

    MockCanControllerWithExtensions controller;
    ReceivedErrorFrameTransmitEvent received;

    CanErrorFrameTransmitHandler cppHandler;
    EXPECT_CALL(controller, AddErrorFrameTransmitHandler(testing::_))
        .WillOnce(testing::DoAll(testing::SaveArg<0>(&cppHandler), testing::Return(SilKit::Services::HandlerId{7})));

    SilKit_HandlerId handlerId{};
    EXPECT_EQ(SilKit_Experimental_CanController_AddErrorFrameTransmitHandler(controller.AsCapi(), &received,
                                                                             &ErrorFrameTransmitHandler, &handlerId),
              SilKit_ReturnCode_SUCCESS);
    EXPECT_EQ(handlerId, SilKit_HandlerId{7});

    ASSERT_TRUE(cppHandler);
    auto* userContext = reinterpret_cast<void*>(0x2076);
    cppHandler(&controller,
               CanErrorFrameTransmitEvent{9ns, SilKit::Services::Can::CanTransmitStatus::Transmitted, userContext});
    EXPECT_EQ(received.controller, controller.AsCapi());
    EXPECT_EQ(received.event.timestamp, 9u);
    EXPECT_EQ(received.event.status, SilKit_CanTransmitStatus_Transmitted);
    EXPECT_EQ(received.event.userContext, userContext);

    EXPECT_CALL(controller, RemoveErrorFrameTransmitHandler(SilKit::Services::HandlerId{7})).Times(1);
    EXPECT_EQ(SilKit_Experimental_CanController_RemoveErrorFrameTransmitHandler(controller.AsCapi(), handlerId),
              SilKit_ReturnCode_SUCCESS);

    EXPECT_EQ(SilKit_Experimental_CanController_AddErrorFrameTransmitHandler(controller.AsCapi(), nullptr, nullptr,
                                                                             &handlerId),
              SilKit_ReturnCode_BADPARAMETER);
    EXPECT_EQ(SilKit_Experimental_CanController_RemoveErrorFrameTransmitHandler(nullptr, 0),
              SilKit_ReturnCode_BADPARAMETER);
}

struct ReceivedErrorEvents
{
    SilKit_Experimental_CanErrorFrameEvent errorFrameEvent{};
    // The affected frame is only valid during the callback
    SilKit_CanFrame affectedFrame{};
    std::vector<uint8_t> affectedData;
    SilKit_Experimental_CanErrorCountersChangeEvent errorCountersChangeEvent{};
    SilKit_CanController* controller{nullptr};
};

void SilKitCALL ErrorFrameHandler(void* context, SilKit_CanController* controller,
                                  SilKit_Experimental_CanErrorFrameEvent* event)
{
    auto received = static_cast<ReceivedErrorEvents*>(context);
    received->errorFrameEvent = *event;
    received->controller = controller;
    if (event->affectedFrame != nullptr)
    {
        received->affectedFrame = *event->affectedFrame;
        received->affectedData.assign(event->affectedFrame->data.data,
                                      event->affectedFrame->data.data + event->affectedFrame->data.size);
    }
    received->errorFrameEvent.affectedFrame = nullptr;
}

void SilKitCALL ErrorCountersChangeHandler(void* context, SilKit_CanController* controller,
                                           SilKit_Experimental_CanErrorCountersChangeEvent* event)
{
    auto received = static_cast<ReceivedErrorEvents*>(context);
    received->errorCountersChangeEvent = *event;
    received->controller = controller;
}

TEST_F(Test_CapiCan, can_controller_error_frame_handler)
{
    using namespace SilKit::Experimental::Services::Can;
    using namespace std::chrono_literals;

    MockCanControllerWithExtensions controller;
    ReceivedErrorEvents received;

    CanErrorFrameHandler cppHandler;
    EXPECT_CALL(controller, AddErrorFrameHandler(testing::_))
        .WillOnce(testing::DoAll(testing::SaveArg<0>(&cppHandler), testing::Return(SilKit::Services::HandlerId{3})));

    SilKit_HandlerId handlerId{};
    EXPECT_EQ(SilKit_Experimental_CanController_AddErrorFrameHandler(controller.AsCapi(), &received, &ErrorFrameHandler,
                                                                     &handlerId),
              SilKit_ReturnCode_SUCCESS);
    EXPECT_EQ(handlerId, SilKit_HandlerId{3});

    ASSERT_TRUE(cppHandler);
    std::vector<uint8_t> affectedPayload{9, 8, 7};
    CanErrorFrameEvent cppEvent{5ns, CanErrorType::BitError, SilKit::Services::TransmitDirection::RX, 17, 6, 8};
    cppEvent.errorSide = CanErrorSide::Rx;
    cppEvent.affectedFrame.canId = 0x42;
    cppEvent.affectedFrame.dlc = 3;
    cppEvent.affectedFrame.dataField = affectedPayload;
    cppHandler(&controller, cppEvent);
    EXPECT_EQ(received.errorFrameEvent.errorSide, SilKit_Experimental_CanErrorSide_Rx);
    EXPECT_EQ(received.affectedFrame.id, 0x42u);
    EXPECT_EQ(received.affectedFrame.dlc, 3u);
    EXPECT_EQ(received.affectedData, affectedPayload);
    EXPECT_EQ(received.controller, controller.AsCapi());
    EXPECT_EQ(received.errorFrameEvent.timestamp, 5u);
    EXPECT_EQ(received.errorFrameEvent.errorType, SilKit_Experimental_CanErrorType_BitError);
    EXPECT_EQ(received.errorFrameEvent.direction, SilKit_Direction_Receive);
    EXPECT_EQ(received.errorFrameEvent.errorBitPosition, 17);
    EXPECT_EQ(received.errorFrameEvent.errorBitsDominant, 6);
    EXPECT_EQ(received.errorFrameEvent.errorBitsRecessive, 8);

    EXPECT_CALL(controller, RemoveErrorFrameHandler(SilKit::Services::HandlerId{3})).Times(1);
    EXPECT_EQ(SilKit_Experimental_CanController_RemoveErrorFrameHandler(controller.AsCapi(), handlerId),
              SilKit_ReturnCode_SUCCESS);
}

TEST_F(Test_CapiCan, can_controller_get_error_counters)
{
    using namespace SilKit::Experimental::Services::Can;

    MockCanControllerWithExtensions controller;
    EXPECT_CALL(controller, GetErrorCounters()).WillOnce(testing::Return(CanErrorCounters{136, 1}));

    uint32_t transmitErrorCount{};
    uint32_t receiveErrorCount{};
    EXPECT_EQ(SilKit_Experimental_CanController_GetErrorCounters(controller.AsCapi(), &transmitErrorCount,
                                                                 &receiveErrorCount),
              SilKit_ReturnCode_SUCCESS);
    EXPECT_EQ(transmitErrorCount, 136u);
    EXPECT_EQ(receiveErrorCount, 1u);

    EXPECT_EQ(SilKit_Experimental_CanController_GetErrorCounters(nullptr, &transmitErrorCount, &receiveErrorCount),
              SilKit_ReturnCode_BADPARAMETER);
    EXPECT_EQ(SilKit_Experimental_CanController_GetErrorCounters(controller.AsCapi(), nullptr, &receiveErrorCount),
              SilKit_ReturnCode_BADPARAMETER);
    EXPECT_EQ(SilKit_Experimental_CanController_GetErrorCounters(controller.AsCapi(), &transmitErrorCount, nullptr),
              SilKit_ReturnCode_BADPARAMETER);
}

TEST_F(Test_CapiCan, can_controller_error_counters_change_handler)
{
    using namespace SilKit::Experimental::Services::Can;
    using namespace std::chrono_literals;

    MockCanControllerWithExtensions controller;
    ReceivedErrorEvents received;

    CanErrorCountersChangeHandler cppHandler;
    EXPECT_CALL(controller, AddErrorCountersChangeHandler(testing::_))
        .WillOnce(testing::DoAll(testing::SaveArg<0>(&cppHandler), testing::Return(SilKit::Services::HandlerId{4})));

    SilKit_HandlerId handlerId{};
    EXPECT_EQ(SilKit_Experimental_CanController_AddErrorCountersChangeHandler(controller.AsCapi(), &received,
                                                                              &ErrorCountersChangeHandler, &handlerId),
              SilKit_ReturnCode_SUCCESS);
    EXPECT_EQ(handlerId, SilKit_HandlerId{4});

    ASSERT_TRUE(cppHandler);
    cppHandler(&controller, CanErrorCountersChangeEvent{6ns, 128, 3, 120, 2});
    EXPECT_EQ(received.controller, controller.AsCapi());
    EXPECT_EQ(received.errorCountersChangeEvent.timestamp, 6u);
    EXPECT_EQ(received.errorCountersChangeEvent.transmitErrorCount, 128u);
    EXPECT_EQ(received.errorCountersChangeEvent.receiveErrorCount, 3u);
    EXPECT_EQ(received.errorCountersChangeEvent.lastTransmitErrorCount, 120u);
    EXPECT_EQ(received.errorCountersChangeEvent.lastReceiveErrorCount, 2u);

    EXPECT_CALL(controller, RemoveErrorCountersChangeHandler(SilKit::Services::HandlerId{4})).Times(1);
    EXPECT_EQ(SilKit_Experimental_CanController_RemoveErrorCountersChangeHandler(controller.AsCapi(), handlerId),
              SilKit_ReturnCode_SUCCESS);
}

TEST_F(Test_CapiCan, can_controller_experimental_nullpointer_params)
{
    MockCanControllerWithExtensions controller;
    auto cController = controller.AsCapi();

    SilKit_CanFrame cf{};
    SilKit_Struct_Init(SilKit_CanFrame, cf);
    SilKit_Experimental_CanTransmitOptions options;
    SilKit_Struct_Init(SilKit_Experimental_CanTransmitOptions, options);
    SilKit_Experimental_CanTransmitQueueConfiguration configuration;
    SilKit_Struct_Init(SilKit_Experimental_CanTransmitQueueConfiguration, configuration);
    SilKit_HandlerId handlerId{};

    EXPECT_EQ(SilKit_Experimental_CanController_SendFrameWithOptions(nullptr, &cf, &options, nullptr),
              SilKit_ReturnCode_BADPARAMETER);
    EXPECT_EQ(SilKit_Experimental_CanController_SendFrameWithOptions(cController, nullptr, &options, nullptr),
              SilKit_ReturnCode_BADPARAMETER);
    EXPECT_EQ(SilKit_Experimental_CanController_SendFrameWithOptions(cController, &cf, nullptr, nullptr),
              SilKit_ReturnCode_BADPARAMETER);
    EXPECT_EQ(SilKit_Experimental_CanController_SetTransmitQueueConfiguration(nullptr, &configuration),
              SilKit_ReturnCode_BADPARAMETER);
    EXPECT_EQ(SilKit_Experimental_CanController_SetTransmitQueueConfiguration(cController, nullptr),
              SilKit_ReturnCode_BADPARAMETER);
    EXPECT_EQ(SilKit_Experimental_CanController_AddErrorFrameHandler(nullptr, nullptr, &ErrorFrameHandler, &handlerId),
              SilKit_ReturnCode_BADPARAMETER);
    EXPECT_EQ(SilKit_Experimental_CanController_AddErrorFrameHandler(cController, nullptr, nullptr, &handlerId),
              SilKit_ReturnCode_BADPARAMETER);
    EXPECT_EQ(SilKit_Experimental_CanController_AddErrorFrameHandler(cController, nullptr, &ErrorFrameHandler, nullptr),
              SilKit_ReturnCode_BADPARAMETER);
    EXPECT_EQ(SilKit_Experimental_CanController_RemoveErrorFrameHandler(nullptr, 0), SilKit_ReturnCode_BADPARAMETER);
    EXPECT_EQ(SilKit_Experimental_CanController_AddErrorCountersChangeHandler(nullptr, nullptr,
                                                                              &ErrorCountersChangeHandler, &handlerId),
              SilKit_ReturnCode_BADPARAMETER);
    EXPECT_EQ(
        SilKit_Experimental_CanController_AddErrorCountersChangeHandler(cController, nullptr, nullptr, &handlerId),
        SilKit_ReturnCode_BADPARAMETER);
    EXPECT_EQ(SilKit_Experimental_CanController_AddErrorCountersChangeHandler(cController, nullptr,
                                                                              &ErrorCountersChangeHandler, nullptr),
              SilKit_ReturnCode_BADPARAMETER);
    EXPECT_EQ(SilKit_Experimental_CanController_RemoveErrorCountersChangeHandler(nullptr, 0),
              SilKit_ReturnCode_BADPARAMETER);
}

TEST_F(Test_CapiCan, can_controller_without_extensions_reports_an_error)
{
    SilKit_Experimental_CanTransmitQueueConfiguration configuration;
    SilKit_Struct_Init(SilKit_Experimental_CanTransmitQueueConfiguration, configuration);

    EXPECT_NE(SilKit_Experimental_CanController_SetTransmitQueueConfiguration((SilKit_CanController*)&mockController,
                                                                              &configuration),
              SilKit_ReturnCode_SUCCESS);
}

} //namespace
