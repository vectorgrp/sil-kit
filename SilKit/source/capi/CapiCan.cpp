// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include <map>
#include <mutex>
#include <cstring>
#include <sstream>

#include "silkit/capi/SilKit.h"
#include "silkit/SilKit.hpp"
#include "capi/CapiImpl.hpp"
#include "silkit/services/can/all.hpp"
#include "silkit/experimental/services/can/CanDatatypesExtensions.hpp"

#include "experimental/services/can/CanControllerExtensionsImpl.hpp"

namespace {

auto ToCanFrame(const SilKit_CanFrame* message) -> SilKit::Services::Can::CanFrame
{
    SilKit::Services::Can::CanFrame frame{};
    frame.canId = message->id;
    frame.flags = message->flags;
    frame.dlc = message->dlc;
    frame.sdt = message->sdt;
    frame.vcid = message->vcid;
    frame.af = message->af;
    frame.dataField = SilKit::Util::ToSpan(message->data);
    return frame;
}

} // namespace


SilKit_ReturnCode SilKitCALL SilKit_CanController_Create(SilKit_CanController** outController,
                                                         SilKit_Participant* participant, const char* cName,
                                                         const char* cNetwork)
try
{
    ASSERT_VALID_OUT_PARAMETER(outController);
    ASSERT_VALID_POINTER_PARAMETER(participant);
    ASSERT_VALID_POINTER_PARAMETER(cName);
    ASSERT_VALID_POINTER_PARAMETER(cNetwork);

    auto cppParticipant = reinterpret_cast<SilKit::IParticipant*>(participant);
    auto canController = cppParticipant->CreateCanController(cName, cNetwork);
    *outController = reinterpret_cast<SilKit_CanController*>(canController);
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_CanController_AddFrameHandler(SilKit_CanController* controller, void* context,
                                                                  SilKit_CanFrameHandler_t callback,
                                                                  SilKit_Direction directionMask,
                                                                  SilKit_HandlerId* outHandlerId)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);
    ASSERT_VALID_HANDLER_PARAMETER(callback);
    ASSERT_VALID_OUT_PARAMETER(outHandlerId);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);
    *outHandlerId = (SilKit_HandlerId)canController->AddFrameHandler(
        [context, controller, callback](SilKit::Services::Can::ICanController* /*ctrl*/,
                                        const SilKit::Services::Can::CanFrameEvent& cppCanFrameEvent) {
        SilKit_CanFrame frame{};
        SilKit_Struct_Init(SilKit_CanFrame, frame);
        frame.id = cppCanFrameEvent.frame.canId;
        frame.flags = cppCanFrameEvent.frame.flags;
        frame.dlc = cppCanFrameEvent.frame.dlc;
        frame.sdt = cppCanFrameEvent.frame.sdt;
        frame.vcid = cppCanFrameEvent.frame.vcid;
        frame.af = cppCanFrameEvent.frame.af;
        frame.data = ToSilKitByteVector(cppCanFrameEvent.frame.dataField);

        SilKit_CanFrameEvent frameEvent{};
        SilKit_Struct_Init(SilKit_CanFrameEvent, frameEvent);
        frameEvent.timestamp = cppCanFrameEvent.timestamp.count();
        frameEvent.frame = &frame;
        frameEvent.direction = static_cast<SilKit_Direction>(cppCanFrameEvent.direction);
        frameEvent.userContext = cppCanFrameEvent.userContext;

        callback(context, controller, &frameEvent);
    },
        directionMask);
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_CanController_RemoveFrameHandler(SilKit_CanController* controller,
                                                                     SilKit_HandlerId handlerId)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);
    canController->RemoveFrameHandler(static_cast<SilKit::Util::HandlerId>(handlerId));
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_CanController_AddFrameTransmitHandler(SilKit_CanController* controller,
                                                                          void* context,
                                                                          SilKit_CanFrameTransmitHandler_t callback,
                                                                          SilKit_CanTransmitStatus statusMask,
                                                                          SilKit_HandlerId* outHandlerId)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);
    ASSERT_VALID_HANDLER_PARAMETER(callback);
    ASSERT_VALID_OUT_PARAMETER(outHandlerId);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);
    *outHandlerId = (SilKit_HandlerId)canController->AddFrameTransmitHandler(
        [callback, context, controller](SilKit::Services::Can::ICanController* /*ctrl*/,
                                        const SilKit::Services::Can::CanFrameTransmitEvent& cppFrameTransmitEvent) {
        SilKit_CanFrameTransmitEvent frameTransmitEvent{};
        SilKit_Struct_Init(SilKit_CanFrameTransmitEvent, frameTransmitEvent);
        frameTransmitEvent.userContext = cppFrameTransmitEvent.userContext;
        frameTransmitEvent.timestamp = cppFrameTransmitEvent.timestamp.count();
        frameTransmitEvent.status = (SilKit_CanTransmitStatus)cppFrameTransmitEvent.status;
        frameTransmitEvent.canId = cppFrameTransmitEvent.canId;
        callback(context, controller, &frameTransmitEvent);
    },
        static_cast<SilKit::Services::Can::CanTransmitStatusMask>(statusMask));
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_CanController_RemoveFrameTransmitHandler(SilKit_CanController* controller,
                                                                             SilKit_HandlerId handlerId)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);
    canController->RemoveFrameTransmitHandler(static_cast<SilKit::Util::HandlerId>(handlerId));
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_CanController_AddStateChangeHandler(SilKit_CanController* controller, void* context,
                                                                        SilKit_CanStateChangeHandler_t callback,
                                                                        SilKit_HandlerId* outHandlerId)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);
    ASSERT_VALID_HANDLER_PARAMETER(callback);
    ASSERT_VALID_OUT_PARAMETER(outHandlerId);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);
    *outHandlerId = (SilKit_HandlerId)canController->AddStateChangeHandler(
        [callback, context, controller](SilKit::Services::Can::ICanController* /*ctrl*/,
                                        const SilKit::Services::Can::CanStateChangeEvent cppStateChangeEvent) {
        SilKit_CanStateChangeEvent stateChangeEvent;
        SilKit_Struct_Init(SilKit_CanStateChangeEvent, stateChangeEvent);
        stateChangeEvent.timestamp = cppStateChangeEvent.timestamp.count();
        stateChangeEvent.state = (SilKit_CanControllerState)cppStateChangeEvent.state;
        callback(context, controller, &stateChangeEvent);
    });
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_CanController_RemoveStateChangeHandler(SilKit_CanController* controller,
                                                                           SilKit_HandlerId handlerId)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);
    canController->RemoveStateChangeHandler(static_cast<SilKit::Util::HandlerId>(handlerId));
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_CanController_AddErrorStateChangeHandler(
    SilKit_CanController* controller, void* context, SilKit_CanErrorStateChangeHandler_t callback,
    SilKit_HandlerId* outHandlerId)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);
    ASSERT_VALID_HANDLER_PARAMETER(callback);
    ASSERT_VALID_OUT_PARAMETER(outHandlerId);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);
    auto cppHandlerId = canController->AddErrorStateChangeHandler(
        [callback, context, controller](
            SilKit::Services::Can::ICanController* /*ctrl*/,
            const SilKit::Services::Can::CanErrorStateChangeEvent cppErrorStateChangeEvent) {
        SilKit_CanErrorStateChangeEvent errorStateChangeEvent;
        SilKit_Struct_Init(SilKit_CanErrorStateChangeEvent, errorStateChangeEvent);
        errorStateChangeEvent.timestamp = cppErrorStateChangeEvent.timestamp.count();
        errorStateChangeEvent.errorState = (SilKit_CanErrorState)cppErrorStateChangeEvent.errorState;
        callback(context, controller, &errorStateChangeEvent);
    });
    *outHandlerId = static_cast<SilKit_HandlerId>(cppHandlerId);
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_CanController_RemoveErrorStateChangeHandler(SilKit_CanController* controller,
                                                                                SilKit_HandlerId handlerId)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);
    canController->RemoveErrorStateChangeHandler(static_cast<SilKit::Util::HandlerId>(handlerId));
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_CanController_SetBaudRate(SilKit_CanController* controller, uint32_t rate,
                                                              uint32_t fdRate, uint32_t xlRate)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);
    canController->SetBaudRate(rate, fdRate, xlRate);
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_CanController_SendFrame(SilKit_CanController* controller, SilKit_CanFrame* message,
                                                            void* transmitContext)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);
    ASSERT_VALID_POINTER_PARAMETER(message);
    ASSERT_VALID_STRUCT_HEADER(message);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);
    canController->SendFrame(ToCanFrame(message), transmitContext);
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_Experimental_CanController_SendFrameWithOptions(
    SilKit_CanController* controller, SilKit_CanFrame* message,
    const SilKit_Experimental_CanTransmitOptions* transmitOptions, void* transmitContext)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);
    ASSERT_VALID_POINTER_PARAMETER(message);
    ASSERT_VALID_STRUCT_HEADER(message);
    ASSERT_VALID_POINTER_PARAMETER(transmitOptions);
    ASSERT_VALID_STRUCT_HEADER(transmitOptions);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);

    SilKit::Experimental::Services::Can::CanTransmitOptions cppTransmitOptions{};
    cppTransmitOptions.maxTransmitAttempts = transmitOptions->maxTransmitAttempts;

    SilKit::Experimental::Services::Can::SendFrameImpl(canController, ToCanFrame(message), cppTransmitOptions,
                                                       transmitContext);
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_Experimental_CanController_SetTransmitQueueConfiguration(
    SilKit_CanController* controller, const SilKit_Experimental_CanTransmitQueueConfiguration* configuration)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);
    ASSERT_VALID_POINTER_PARAMETER(configuration);
    ASSERT_VALID_STRUCT_HEADER(configuration);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);

    SilKit::Experimental::Services::Can::CanTransmitQueueConfiguration cppConfiguration{};
    cppConfiguration.mode = static_cast<SilKit::Experimental::Services::Can::CanTransmitQueueMode>(configuration->mode);
    cppConfiguration.limit = configuration->limit;

    SilKit::Experimental::Services::Can::SetTransmitQueueConfigurationImpl(canController, cppConfiguration);
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_Experimental_CanController_GetErrorCounters(SilKit_CanController* controller,
                                                                                uint32_t* outTransmitErrorCount,
                                                                                uint32_t* outReceiveErrorCount)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);
    ASSERT_VALID_OUT_PARAMETER(outTransmitErrorCount);
    ASSERT_VALID_OUT_PARAMETER(outReceiveErrorCount);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);
    const auto errorCounters = SilKit::Experimental::Services::Can::GetErrorCountersImpl(canController);
    *outTransmitErrorCount = errorCounters.transmitErrorCount;
    *outReceiveErrorCount = errorCounters.receiveErrorCount;
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_Experimental_CanController_SendErrorFrame(
    SilKit_CanController* controller, const SilKit_Experimental_CanErrorFrameRequest* errorFrame, void* userContext)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);
    ASSERT_VALID_POINTER_PARAMETER(errorFrame);
    ASSERT_VALID_STRUCT_HEADER(errorFrame);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);

    SilKit::Experimental::Services::Can::CanErrorFrameRequest cppErrorFrame{};
    cppErrorFrame.errorType = static_cast<SilKit::Experimental::Services::Can::CanErrorType>(errorFrame->errorType);
    cppErrorFrame.errorSide = static_cast<SilKit::Experimental::Services::Can::CanErrorSide>(errorFrame->errorSide);
    cppErrorFrame.errorBitPosition = errorFrame->errorBitPosition;
    cppErrorFrame.errorBitsDominant = errorFrame->errorBitsDominant;
    cppErrorFrame.errorBitsRecessive = errorFrame->errorBitsRecessive;

    SilKit::Experimental::Services::Can::SendErrorFrameImpl(canController, cppErrorFrame, userContext);
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_Experimental_CanController_AddErrorFrameTransmitHandler(
    SilKit_CanController* controller, void* context, SilKit_Experimental_CanErrorFrameTransmitHandler_t callback,
    SilKit_HandlerId* outHandlerId)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);
    ASSERT_VALID_HANDLER_PARAMETER(callback);
    ASSERT_VALID_OUT_PARAMETER(outHandlerId);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);
    auto cppHandlerId = SilKit::Experimental::Services::Can::AddErrorFrameTransmitHandlerImpl(
        canController,
        [callback, context, controller](
            SilKit::Services::Can::ICanController* /*ctrl*/,
            const SilKit::Experimental::Services::Can::CanErrorFrameTransmitEvent& cppErrorFrameTransmitEvent) {
        SilKit_Experimental_CanErrorFrameTransmitEvent errorFrameTransmitEvent;
        SilKit_Struct_Init(SilKit_Experimental_CanErrorFrameTransmitEvent, errorFrameTransmitEvent);
        errorFrameTransmitEvent.timestamp = cppErrorFrameTransmitEvent.timestamp.count();
        errorFrameTransmitEvent.status = (SilKit_CanTransmitStatus)cppErrorFrameTransmitEvent.status;
        errorFrameTransmitEvent.userContext = cppErrorFrameTransmitEvent.userContext;
        callback(context, controller, &errorFrameTransmitEvent);
    });
    *outHandlerId = static_cast<SilKit_HandlerId>(cppHandlerId);
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_Experimental_CanController_AddFrameWithChecksumsHandler(
    SilKit_CanController* controller, void* context, SilKit_Experimental_CanFrameWithChecksumsHandler_t callback,
    SilKit_Direction directionMask, SilKit_HandlerId* outHandlerId)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);
    ASSERT_VALID_HANDLER_PARAMETER(callback);
    ASSERT_VALID_OUT_PARAMETER(outHandlerId);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);
    auto cppHandlerId = SilKit::Experimental::Services::Can::AddFrameWithChecksumsHandlerImpl(
        canController,
        [callback, context, controller](
            SilKit::Services::Can::ICanController* /*ctrl*/,
            const SilKit::Experimental::Services::Can::CanFrameEventWithChecksums& cppEvent) {
        const auto& cppFrameEvent = cppEvent.frameEvent;
        SilKit_CanFrame frame;
        SilKit_Struct_Init(SilKit_CanFrame, frame);
        frame.id = cppFrameEvent.frame.canId;
        frame.flags = cppFrameEvent.frame.flags;
        frame.dlc = cppFrameEvent.frame.dlc;
        frame.sdt = cppFrameEvent.frame.sdt;
        frame.vcid = cppFrameEvent.frame.vcid;
        frame.af = cppFrameEvent.frame.af;
        frame.data = ToSilKitByteVector(cppFrameEvent.frame.dataField);

        SilKit_CanFrameEvent frameEvent;
        SilKit_Struct_Init(SilKit_CanFrameEvent, frameEvent);
        frameEvent.timestamp = cppFrameEvent.timestamp.count();
        frameEvent.frame = &frame;
        frameEvent.direction = static_cast<SilKit_Direction>(cppFrameEvent.direction);
        frameEvent.userContext = cppFrameEvent.userContext;

        SilKit_Experimental_CanFrameEventWithChecksums event;
        SilKit_Struct_Init(SilKit_Experimental_CanFrameEventWithChecksums, event);
        event.frameEvent = &frameEvent;
        event.crc = cppEvent.checksums.crc;
        event.pcrc = cppEvent.checksums.pcrc;
        event.sbc = cppEvent.checksums.sbc;
        event.sbcParity = cppEvent.checksums.sbcParity;
        event.fcp = cppEvent.checksums.fcp;
        event.validFields = cppEvent.checksums.validFields;

        callback(context, controller, &event);
    },
        static_cast<SilKit::Services::DirectionMask>(directionMask));
    *outHandlerId = static_cast<SilKit_HandlerId>(cppHandlerId);
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_Experimental_CanController_RemoveFrameWithChecksumsHandler(
    SilKit_CanController* controller, SilKit_HandlerId handlerId)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);
    SilKit::Experimental::Services::Can::RemoveFrameWithChecksumsHandlerImpl(
        canController, static_cast<SilKit::Util::HandlerId>(handlerId));
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_Experimental_CanController_RemoveErrorFrameTransmitHandler(
    SilKit_CanController* controller, SilKit_HandlerId handlerId)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);
    SilKit::Experimental::Services::Can::RemoveErrorFrameTransmitHandlerImpl(
        canController, static_cast<SilKit::Util::HandlerId>(handlerId));
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_Experimental_CanController_AddErrorFrameHandler(
    SilKit_CanController* controller, void* context, SilKit_Experimental_CanErrorFrameHandler_t callback,
    SilKit_HandlerId* outHandlerId)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);
    ASSERT_VALID_HANDLER_PARAMETER(callback);
    ASSERT_VALID_OUT_PARAMETER(outHandlerId);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);
    auto cppHandlerId = SilKit::Experimental::Services::Can::AddErrorFrameHandlerImpl(
        canController, [callback, context, controller](
                           SilKit::Services::Can::ICanController* /*ctrl*/,
                           const SilKit::Experimental::Services::Can::CanErrorFrameEvent& cppErrorFrameEvent) {
        SilKit_Experimental_CanErrorFrameEvent errorFrameEvent;
        SilKit_Struct_Init(SilKit_Experimental_CanErrorFrameEvent, errorFrameEvent);
        errorFrameEvent.timestamp = cppErrorFrameEvent.timestamp.count();
        errorFrameEvent.errorType = (SilKit_Experimental_CanErrorType)cppErrorFrameEvent.errorType;
        errorFrameEvent.direction = (SilKit_Direction)cppErrorFrameEvent.direction;
        errorFrameEvent.errorBitPosition = cppErrorFrameEvent.errorBitPosition;
        errorFrameEvent.errorBitsDominant = cppErrorFrameEvent.errorBitsDominant;
        errorFrameEvent.errorBitsRecessive = cppErrorFrameEvent.errorBitsRecessive;
        errorFrameEvent.errorSide = (SilKit_Experimental_CanErrorSide)cppErrorFrameEvent.errorSide;

        const auto& cppAffectedFrame = cppErrorFrameEvent.affectedFrame;
        SilKit_CanFrame affectedFrame;
        SilKit_Struct_Init(SilKit_CanFrame, affectedFrame);
        affectedFrame.id = cppAffectedFrame.canId;
        affectedFrame.flags = cppAffectedFrame.flags;
        affectedFrame.dlc = cppAffectedFrame.dlc;
        affectedFrame.sdt = cppAffectedFrame.sdt;
        affectedFrame.vcid = cppAffectedFrame.vcid;
        affectedFrame.af = cppAffectedFrame.af;
        affectedFrame.data = ToSilKitByteVector(cppAffectedFrame.dataField);
        errorFrameEvent.affectedFrame = &affectedFrame;

        callback(context, controller, &errorFrameEvent);
    });
    *outHandlerId = static_cast<SilKit_HandlerId>(cppHandlerId);
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_Experimental_CanController_RemoveErrorFrameHandler(SilKit_CanController* controller,
                                                                                       SilKit_HandlerId handlerId)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);
    SilKit::Experimental::Services::Can::RemoveErrorFrameHandlerImpl(canController,
                                                                     static_cast<SilKit::Util::HandlerId>(handlerId));
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_Experimental_CanController_AddErrorCountersChangeHandler(
    SilKit_CanController* controller, void* context, SilKit_Experimental_CanErrorCountersChangeHandler_t callback,
    SilKit_HandlerId* outHandlerId)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);
    ASSERT_VALID_HANDLER_PARAMETER(callback);
    ASSERT_VALID_OUT_PARAMETER(outHandlerId);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);
    auto cppHandlerId = SilKit::Experimental::Services::Can::AddErrorCountersChangeHandlerImpl(
        canController,
        [callback, context, controller](
            SilKit::Services::Can::ICanController* /*ctrl*/,
            const SilKit::Experimental::Services::Can::CanErrorCountersChangeEvent& cppErrorCountersChangeEvent) {
        SilKit_Experimental_CanErrorCountersChangeEvent errorCountersChangeEvent;
        SilKit_Struct_Init(SilKit_Experimental_CanErrorCountersChangeEvent, errorCountersChangeEvent);
        errorCountersChangeEvent.timestamp = cppErrorCountersChangeEvent.timestamp.count();
        errorCountersChangeEvent.transmitErrorCount = cppErrorCountersChangeEvent.transmitErrorCount;
        errorCountersChangeEvent.receiveErrorCount = cppErrorCountersChangeEvent.receiveErrorCount;
        errorCountersChangeEvent.lastTransmitErrorCount = cppErrorCountersChangeEvent.lastTransmitErrorCount;
        errorCountersChangeEvent.lastReceiveErrorCount = cppErrorCountersChangeEvent.lastReceiveErrorCount;
        callback(context, controller, &errorCountersChangeEvent);
    });
    *outHandlerId = static_cast<SilKit_HandlerId>(cppHandlerId);
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_Experimental_CanController_RemoveErrorCountersChangeHandler(
    SilKit_CanController* controller, SilKit_HandlerId handlerId)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);
    SilKit::Experimental::Services::Can::RemoveErrorCountersChangeHandlerImpl(
        canController, static_cast<SilKit::Util::HandlerId>(handlerId));
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_CanController_Start(SilKit_CanController* controller)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);
    canController->Start();
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_CanController_Stop(SilKit_CanController* controller)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);
    canController->Stop();
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_CanController_Reset(SilKit_CanController* controller)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);
    canController->Reset();
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS


SilKit_ReturnCode SilKitCALL SilKit_CanController_Sleep(SilKit_CanController* controller)
try
{
    ASSERT_VALID_POINTER_PARAMETER(controller);

    auto canController = reinterpret_cast<SilKit::Services::Can::ICanController*>(controller);
    canController->Sleep();
    return SilKit_ReturnCode_SUCCESS;
}
CAPI_CATCH_EXCEPTIONS
