// SPDX-FileCopyrightText: 2023 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include <unordered_map>

#include "silkit/capi/Can.h"

#include "silkit/services/can/ICanController.hpp"
#include "silkit/experimental/services/can/CanDatatypesExtensions.hpp"


namespace SilKit {
DETAIL_SILKIT_DETAIL_VN_NAMESPACE_BEGIN
namespace Impl {
namespace Services {
namespace Can {

class CanController : public SilKit::Services::Can::ICanController
{
public:
    inline CanController(SilKit_Participant* participant, const std::string& canonicalName,
                         const std::string& networkName);

    inline ~CanController() override = default;

    inline void SetBaudRate(uint32_t rate, uint32_t fdRate, uint32_t xlRate) override;

    inline void Reset() override;

    inline void Start() override;

    inline void Stop() override;

    inline void Sleep() override;

    inline void SendFrame(const SilKit::Services::Can::CanFrame& msg, void* userContext) override;

    inline auto AddFrameHandler(FrameHandler handler,
                                SilKit::Services::DirectionMask directionMask) -> Util::HandlerId override;

    inline void RemoveFrameHandler(Util::HandlerId handlerId) override;

    inline auto AddStateChangeHandler(StateChangeHandler handler) -> Util::HandlerId override;

    inline void RemoveStateChangeHandler(Util::HandlerId handlerId) override;

    inline auto AddErrorStateChangeHandler(ErrorStateChangeHandler handler) -> Util::HandlerId override;

    inline void RemoveErrorStateChangeHandler(Util::HandlerId handlerId) override;

    inline auto AddFrameTransmitHandler(FrameTransmitHandler handler,
                                        SilKit::Services::Can::CanTransmitStatusMask statusMask)
        -> Util::HandlerId override;

    inline void RemoveFrameTransmitHandler(SilKit::Util::HandlerId handlerId) override;

public:
    inline auto ExperimentalAddErrorFrameHandler(SilKit::Experimental::Services::Can::CanErrorFrameHandler handler)
        -> SilKit::Util::HandlerId;

    inline void ExperimentalRemoveErrorFrameHandler(SilKit::Util::HandlerId handlerId);

    inline auto ExperimentalAddErrorCountersChangeHandler(
        SilKit::Experimental::Services::Can::CanErrorCountersChangeHandler handler) -> SilKit::Util::HandlerId;

    inline void ExperimentalRemoveErrorCountersChangeHandler(SilKit::Util::HandlerId handlerId);

    inline void ExperimentalSendFrame(const SilKit::Services::Can::CanFrame& msg,
                                      const SilKit::Experimental::Services::Can::CanTransmitOptions& transmitOptions,
                                      void* userContext);

    inline void ExperimentalSetTransmitQueueConfiguration(
        const SilKit::Experimental::Services::Can::CanTransmitQueueConfiguration& configuration);

    inline auto ExperimentalGetErrorCounters() const -> SilKit::Experimental::Services::Can::CanErrorCounters;

    inline void ExperimentalSendErrorFrame(const SilKit::Experimental::Services::Can::CanErrorFrameRequest& errorFrame,
                                           void* userContext);

    inline auto ExperimentalAddErrorFrameTransmitHandler(
        SilKit::Experimental::Services::Can::CanErrorFrameTransmitHandler handler) -> SilKit::Util::HandlerId;

    inline void ExperimentalRemoveErrorFrameTransmitHandler(SilKit::Util::HandlerId handlerId);

    inline auto ExperimentalAddFrameWithChecksumsHandler(
        SilKit::Experimental::Services::Can::CanFrameWithChecksumsHandler handler,
        SilKit::Services::DirectionMask directionMask) -> SilKit::Util::HandlerId;

    inline void ExperimentalRemoveFrameWithChecksumsHandler(SilKit::Util::HandlerId handlerId);

private:
    inline static auto MakeSilKitCanFrame(const SilKit::Services::Can::CanFrame& msg) -> SilKit_CanFrame;

private:
    template <typename HandlerFunction>
    struct HandlerData
    {
        SilKit::Services::Can::ICanController* controller{nullptr};
        HandlerFunction handler{};
    };

    template <typename HandlerFunction>
    using HandlerDataMap = std::unordered_map<SilKit::Util::HandlerId, std::unique_ptr<HandlerData<HandlerFunction>>>;

private:
    SilKit_CanController* _canController{nullptr};

    HandlerDataMap<FrameHandler> _frameHandlers;
    HandlerDataMap<StateChangeHandler> _stateChangeHandlers;
    HandlerDataMap<ErrorStateChangeHandler> _errorStateChangeHandlers;
    HandlerDataMap<FrameTransmitHandler> _frameTransmitHandlers;
    HandlerDataMap<SilKit::Experimental::Services::Can::CanErrorFrameHandler> _errorFrameHandlers;
    HandlerDataMap<SilKit::Experimental::Services::Can::CanErrorCountersChangeHandler> _errorCountersChangeHandlers;
    HandlerDataMap<SilKit::Experimental::Services::Can::CanErrorFrameTransmitHandler> _errorFrameTransmitHandlers;
    HandlerDataMap<SilKit::Experimental::Services::Can::CanFrameWithChecksumsHandler> _frameWithChecksumsHandlers;
};

} // namespace Can
} // namespace Services
} // namespace Impl
DETAIL_SILKIT_DETAIL_VN_NAMESPACE_CLOSE
} // namespace SilKit


// ================================================================================
//  Inline Implementations
// ================================================================================

#include "silkit/capi/InterfaceIdentifiers.h"

#include "silkit/detail/impl/ThrowOnError.hpp"

namespace SilKit {
DETAIL_SILKIT_DETAIL_VN_NAMESPACE_BEGIN
namespace Impl {
namespace Services {
namespace Can {

CanController::CanController(SilKit_Participant* participant, const std::string& canonicalName,
                             const std::string& networkName)
{
    const auto returnCode =
        SilKit_CanController_Create(&_canController, participant, canonicalName.c_str(), networkName.c_str());
    ThrowOnError(returnCode);
}

void CanController::SetBaudRate(uint32_t rate, uint32_t fdRate, uint32_t xlRate)
{
    const auto returnCode = SilKit_CanController_SetBaudRate(_canController, rate, fdRate, xlRate);
    ThrowOnError(returnCode);
}

void CanController::Reset()
{
    const auto returnCode = SilKit_CanController_Reset(_canController);
    ThrowOnError(returnCode);
}

void CanController::Start()
{
    const auto returnCode = SilKit_CanController_Start(_canController);
    ThrowOnError(returnCode);
}

void CanController::Stop()
{
    const auto returnCode = SilKit_CanController_Stop(_canController);
    ThrowOnError(returnCode);
}

void CanController::Sleep()
{
    const auto returnCode = SilKit_CanController_Sleep(_canController);
    ThrowOnError(returnCode);
}

auto CanController::MakeSilKitCanFrame(const SilKit::Services::Can::CanFrame& msg) -> SilKit_CanFrame
{
    SilKit_CanFrame canFrame;
    SilKit_Struct_Init(SilKit_CanFrame, canFrame);
    canFrame.id = msg.canId;
    canFrame.flags = msg.flags;
    canFrame.dlc = msg.dlc;
    canFrame.sdt = msg.sdt;
    canFrame.vcid = msg.vcid;
    canFrame.af = msg.af;
    canFrame.data = ToSilKitByteVector(msg.dataField);
    return canFrame;
}

void CanController::SendFrame(const SilKit::Services::Can::CanFrame& msg, void* userContext)
{
    auto canFrame = MakeSilKitCanFrame(msg);

    const auto returnCode = SilKit_CanController_SendFrame(_canController, &canFrame, userContext);
    ThrowOnError(returnCode);
}

auto CanController::AddFrameHandler(FrameHandler handler,
                                    SilKit::Services::DirectionMask directionMask) -> Util::HandlerId
{
    const auto cHandler = [](void* context, SilKit_CanController* controller, SilKit_CanFrameEvent* frameEvent) {
        SILKIT_UNUSED_ARG(controller);

        SilKit::Services::Can::CanFrameEvent event{};
        event.timestamp = std::chrono::nanoseconds{frameEvent->timestamp};
        event.frame.canId = frameEvent->frame->id;
        event.frame.flags = frameEvent->frame->flags;
        event.frame.dlc = frameEvent->frame->dlc;
        event.frame.sdt = frameEvent->frame->sdt;
        event.frame.vcid = frameEvent->frame->vcid;
        event.frame.af = frameEvent->frame->af;
        event.frame.dataField = SilKit::Util::ToSpan(frameEvent->frame->data);
        event.direction = static_cast<SilKit::Services::TransmitDirection>(frameEvent->direction);
        event.userContext = frameEvent->userContext;

        const auto data = static_cast<HandlerData<FrameHandler>*>(context);
        data->handler(data->controller, event);
    };

    SilKit_HandlerId handlerId;

    auto handlerData = std::make_unique<HandlerData<FrameHandler>>();
    handlerData->controller = this;
    handlerData->handler = std::move(handler);

    const auto returnCode = SilKit_CanController_AddFrameHandler(
        _canController, handlerData.get(), cHandler, static_cast<SilKit_Direction>(directionMask), &handlerId);
    ThrowOnError(returnCode);

    _frameHandlers.emplace(static_cast<SilKit::Util::HandlerId>(handlerId), std::move(handlerData));

    return static_cast<SilKit::Services::HandlerId>(handlerId);
}

void CanController::RemoveFrameHandler(Util::HandlerId handlerId)
{
    const auto returnCode =
        SilKit_CanController_RemoveFrameHandler(_canController, static_cast<SilKit_HandlerId>(handlerId));
    ThrowOnError(returnCode);

    _frameHandlers.erase(handlerId);
}

auto CanController::AddStateChangeHandler(StateChangeHandler handler) -> Util::HandlerId
{
    const auto cHandler = [](void* context, SilKit_CanController* controller,
                             SilKit_CanStateChangeEvent* stateChangeEvent) {
        SILKIT_UNUSED_ARG(controller);

        SilKit::Services::Can::CanStateChangeEvent event{};
        event.timestamp = std::chrono::nanoseconds{stateChangeEvent->timestamp};
        event.state = static_cast<SilKit::Services::Can::CanControllerState>(stateChangeEvent->state);

        const auto data = static_cast<HandlerData<StateChangeHandler>*>(context);
        data->handler(data->controller, event);
    };

    SilKit_HandlerId handlerId;

    auto handlerData = std::make_unique<HandlerData<StateChangeHandler>>();
    handlerData->controller = this;
    handlerData->handler = std::move(handler);

    const auto returnCode =
        SilKit_CanController_AddStateChangeHandler(_canController, handlerData.get(), cHandler, &handlerId);
    ThrowOnError(returnCode);

    _stateChangeHandlers.emplace(static_cast<SilKit::Util::HandlerId>(handlerId), std::move(handlerData));

    return static_cast<SilKit::Services::HandlerId>(handlerId);
}

void CanController::RemoveStateChangeHandler(Util::HandlerId handlerId)
{
    const auto returnCode =
        SilKit_CanController_RemoveStateChangeHandler(_canController, static_cast<SilKit_HandlerId>(handlerId));
    ThrowOnError(returnCode);

    _stateChangeHandlers.erase(handlerId);
}

auto CanController::AddErrorStateChangeHandler(ErrorStateChangeHandler handler) -> Util::HandlerId
{
    const auto cHandler = [](void* context, SilKit_CanController* controller,
                             SilKit_CanErrorStateChangeEvent* errorStateChangeEvent) {
        SILKIT_UNUSED_ARG(controller);

        SilKit::Services::Can::CanErrorStateChangeEvent event{};
        event.timestamp = std::chrono::nanoseconds{errorStateChangeEvent->timestamp};
        event.errorState = static_cast<SilKit::Services::Can::CanErrorState>(errorStateChangeEvent->errorState);

        const auto data = static_cast<HandlerData<ErrorStateChangeHandler>*>(context);
        data->handler(data->controller, event);
    };

    SilKit_HandlerId handlerId;

    auto handlerData = std::make_unique<HandlerData<ErrorStateChangeHandler>>();
    handlerData->controller = this;
    handlerData->handler = std::move(handler);

    const auto returnCode =
        SilKit_CanController_AddErrorStateChangeHandler(_canController, handlerData.get(), cHandler, &handlerId);
    ThrowOnError(returnCode);

    _errorStateChangeHandlers.emplace(static_cast<SilKit::Util::HandlerId>(handlerId), std::move(handlerData));

    return static_cast<SilKit::Services::HandlerId>(handlerId);
}

void CanController::RemoveErrorStateChangeHandler(Util::HandlerId handlerId)
{
    const auto returnCode =
        SilKit_CanController_RemoveErrorStateChangeHandler(_canController, static_cast<SilKit_HandlerId>(handlerId));
    ThrowOnError(returnCode);

    _errorStateChangeHandlers.erase(handlerId);
}

auto CanController::AddFrameTransmitHandler(FrameTransmitHandler handler,
                                            SilKit::Services::Can::CanTransmitStatusMask statusMask) -> Util::HandlerId
{
    const auto cHandler = [](void* context, SilKit_CanController* controller,
                             SilKit_CanFrameTransmitEvent* frameTransmitEvent) {
        SILKIT_UNUSED_ARG(controller);

        SilKit::Services::Can::CanFrameTransmitEvent event{};
        event.userContext = frameTransmitEvent->userContext;
        event.timestamp = std::chrono::nanoseconds{frameTransmitEvent->timestamp};
        event.status = static_cast<SilKit::Services::Can::CanTransmitStatus>(frameTransmitEvent->status);

        if (SK_ID_GET_VERSION(SilKit_Struct_GetId((*frameTransmitEvent))) >= 2)
        {
            event.canId = frameTransmitEvent->canId;
        }

        const auto data = static_cast<HandlerData<FrameTransmitHandler>*>(context);
        data->handler(data->controller, event);
    };

    SilKit_HandlerId handlerId;

    auto handlerData = std::make_unique<HandlerData<FrameTransmitHandler>>();
    handlerData->controller = this;
    handlerData->handler = std::move(handler);

    const auto returnCode = SilKit_CanController_AddFrameTransmitHandler(
        _canController, handlerData.get(), cHandler, static_cast<SilKit_CanTransmitStatus>(statusMask), &handlerId);
    ThrowOnError(returnCode);

    _frameTransmitHandlers.emplace(static_cast<SilKit::Util::HandlerId>(handlerId), std::move(handlerData));

    return static_cast<SilKit::Services::HandlerId>(handlerId);
}

void CanController::RemoveFrameTransmitHandler(SilKit::Util::HandlerId handlerId)
{
    const auto returnCode =
        SilKit_CanController_RemoveFrameTransmitHandler(_canController, static_cast<SilKit_HandlerId>(handlerId));
    ThrowOnError(returnCode);

    _frameTransmitHandlers.erase(handlerId);
}

auto CanController::ExperimentalAddErrorFrameHandler(SilKit::Experimental::Services::Can::CanErrorFrameHandler handler)
    -> SilKit::Util::HandlerId
{
    using SilKit::Experimental::Services::Can::CanErrorFrameHandler;

    const auto cHandler = [](void* context, SilKit_CanController* controller,
                             SilKit_Experimental_CanErrorFrameEvent* errorFrameEvent) {
        SILKIT_UNUSED_ARG(controller);

        SilKit::Experimental::Services::Can::CanErrorFrameEvent event{};
        event.timestamp = std::chrono::nanoseconds{errorFrameEvent->timestamp};
        event.errorType = static_cast<SilKit::Experimental::Services::Can::CanErrorType>(errorFrameEvent->errorType);
        event.direction = static_cast<SilKit::Services::TransmitDirection>(errorFrameEvent->direction);
        event.errorBitPosition = errorFrameEvent->errorBitPosition;
        event.errorBitsDominant = errorFrameEvent->errorBitsDominant;
        event.errorBitsRecessive = errorFrameEvent->errorBitsRecessive;
        event.errorSide = static_cast<SilKit::Experimental::Services::Can::CanErrorSide>(errorFrameEvent->errorSide);
        if (errorFrameEvent->affectedFrame != nullptr)
        {
            const SilKit_CanFrame& affectedFrame = *errorFrameEvent->affectedFrame;
            event.affectedFrame.canId = affectedFrame.id;
            event.affectedFrame.flags = affectedFrame.flags;
            event.affectedFrame.dlc = affectedFrame.dlc;
            event.affectedFrame.sdt = affectedFrame.sdt;
            event.affectedFrame.vcid = affectedFrame.vcid;
            event.affectedFrame.af = affectedFrame.af;
            event.affectedFrame.dataField = SilKit::Util::ToSpan(affectedFrame.data);
        }

        const auto data = static_cast<HandlerData<CanErrorFrameHandler>*>(context);
        data->handler(data->controller, event);
    };

    SilKit_HandlerId handlerId;

    auto handlerData = std::make_unique<HandlerData<CanErrorFrameHandler>>();
    handlerData->controller = this;
    handlerData->handler = std::move(handler);

    const auto returnCode =
        SilKit_Experimental_CanController_AddErrorFrameHandler(_canController, handlerData.get(), cHandler, &handlerId);
    ThrowOnError(returnCode);

    _errorFrameHandlers.emplace(static_cast<SilKit::Util::HandlerId>(handlerId), std::move(handlerData));

    return static_cast<SilKit::Services::HandlerId>(handlerId);
}

void CanController::ExperimentalRemoveErrorFrameHandler(SilKit::Util::HandlerId handlerId)
{
    const auto returnCode = SilKit_Experimental_CanController_RemoveErrorFrameHandler(
        _canController, static_cast<SilKit_HandlerId>(handlerId));
    ThrowOnError(returnCode);

    _errorFrameHandlers.erase(handlerId);
}

auto CanController::ExperimentalAddErrorCountersChangeHandler(
    SilKit::Experimental::Services::Can::CanErrorCountersChangeHandler handler) -> SilKit::Util::HandlerId
{
    using SilKit::Experimental::Services::Can::CanErrorCountersChangeHandler;

    const auto cHandler = [](void* context, SilKit_CanController* controller,
                             SilKit_Experimental_CanErrorCountersChangeEvent* errorCountersChangeEvent) {
        SILKIT_UNUSED_ARG(controller);

        SilKit::Experimental::Services::Can::CanErrorCountersChangeEvent event{};
        event.timestamp = std::chrono::nanoseconds{errorCountersChangeEvent->timestamp};
        event.transmitErrorCount = errorCountersChangeEvent->transmitErrorCount;
        event.receiveErrorCount = errorCountersChangeEvent->receiveErrorCount;
        event.lastTransmitErrorCount = errorCountersChangeEvent->lastTransmitErrorCount;
        event.lastReceiveErrorCount = errorCountersChangeEvent->lastReceiveErrorCount;

        const auto data = static_cast<HandlerData<CanErrorCountersChangeHandler>*>(context);
        data->handler(data->controller, event);
    };

    SilKit_HandlerId handlerId;

    auto handlerData = std::make_unique<HandlerData<CanErrorCountersChangeHandler>>();
    handlerData->controller = this;
    handlerData->handler = std::move(handler);

    const auto returnCode = SilKit_Experimental_CanController_AddErrorCountersChangeHandler(
        _canController, handlerData.get(), cHandler, &handlerId);
    ThrowOnError(returnCode);

    _errorCountersChangeHandlers.emplace(static_cast<SilKit::Util::HandlerId>(handlerId), std::move(handlerData));

    return static_cast<SilKit::Services::HandlerId>(handlerId);
}

void CanController::ExperimentalRemoveErrorCountersChangeHandler(SilKit::Util::HandlerId handlerId)
{
    const auto returnCode = SilKit_Experimental_CanController_RemoveErrorCountersChangeHandler(
        _canController, static_cast<SilKit_HandlerId>(handlerId));
    ThrowOnError(returnCode);

    _errorCountersChangeHandlers.erase(handlerId);
}

void CanController::ExperimentalSendFrame(
    const SilKit::Services::Can::CanFrame& msg,
    const SilKit::Experimental::Services::Can::CanTransmitOptions& transmitOptions, void* userContext)
{
    auto canFrame = MakeSilKitCanFrame(msg);

    SilKit_Experimental_CanTransmitOptions cTransmitOptions;
    SilKit_Struct_Init(SilKit_Experimental_CanTransmitOptions, cTransmitOptions);
    cTransmitOptions.maxTransmitAttempts = transmitOptions.maxTransmitAttempts;

    const auto returnCode = SilKit_Experimental_CanController_SendFrameWithOptions(_canController, &canFrame,
                                                                                   &cTransmitOptions, userContext);
    ThrowOnError(returnCode);
}

void CanController::ExperimentalSetTransmitQueueConfiguration(
    const SilKit::Experimental::Services::Can::CanTransmitQueueConfiguration& configuration)
{
    SilKit_Experimental_CanTransmitQueueConfiguration cConfiguration;
    SilKit_Struct_Init(SilKit_Experimental_CanTransmitQueueConfiguration, cConfiguration);
    cConfiguration.mode = static_cast<SilKit_Experimental_CanTransmitQueueMode>(configuration.mode);
    cConfiguration.limit = configuration.limit;

    const auto returnCode =
        SilKit_Experimental_CanController_SetTransmitQueueConfiguration(_canController, &cConfiguration);
    ThrowOnError(returnCode);
}

auto CanController::ExperimentalGetErrorCounters() const -> SilKit::Experimental::Services::Can::CanErrorCounters
{
    SilKit::Experimental::Services::Can::CanErrorCounters errorCounters{};
    const auto returnCode = SilKit_Experimental_CanController_GetErrorCounters(
        _canController, &errorCounters.transmitErrorCount, &errorCounters.receiveErrorCount);
    ThrowOnError(returnCode);
    return errorCounters;
}

void CanController::ExperimentalSendErrorFrame(
    const SilKit::Experimental::Services::Can::CanErrorFrameRequest& errorFrame, void* userContext)
{
    SilKit_Experimental_CanErrorFrameRequest cErrorFrame;
    SilKit_Struct_Init(SilKit_Experimental_CanErrorFrameRequest, cErrorFrame);
    cErrorFrame.errorType = static_cast<SilKit_Experimental_CanErrorType>(errorFrame.errorType);
    cErrorFrame.errorSide = static_cast<SilKit_Experimental_CanErrorSide>(errorFrame.errorSide);
    cErrorFrame.errorBitPosition = errorFrame.errorBitPosition;
    cErrorFrame.errorBitsDominant = errorFrame.errorBitsDominant;
    cErrorFrame.errorBitsRecessive = errorFrame.errorBitsRecessive;

    const auto returnCode = SilKit_Experimental_CanController_SendErrorFrame(_canController, &cErrorFrame, userContext);
    ThrowOnError(returnCode);
}

auto CanController::ExperimentalAddErrorFrameTransmitHandler(
    SilKit::Experimental::Services::Can::CanErrorFrameTransmitHandler handler) -> SilKit::Util::HandlerId
{
    using SilKit::Experimental::Services::Can::CanErrorFrameTransmitHandler;

    const auto cHandler = [](void* context, SilKit_CanController* controller,
                             SilKit_Experimental_CanErrorFrameTransmitEvent* errorFrameTransmitEvent) {
        SILKIT_UNUSED_ARG(controller);

        SilKit::Experimental::Services::Can::CanErrorFrameTransmitEvent event{};
        event.timestamp = std::chrono::nanoseconds{errorFrameTransmitEvent->timestamp};
        event.status = static_cast<SilKit::Services::Can::CanTransmitStatus>(errorFrameTransmitEvent->status);
        event.userContext = errorFrameTransmitEvent->userContext;

        const auto data = static_cast<HandlerData<CanErrorFrameTransmitHandler>*>(context);
        data->handler(data->controller, event);
    };

    SilKit_HandlerId handlerId;

    auto handlerData = std::make_unique<HandlerData<CanErrorFrameTransmitHandler>>();
    handlerData->controller = this;
    handlerData->handler = std::move(handler);

    const auto returnCode = SilKit_Experimental_CanController_AddErrorFrameTransmitHandler(
        _canController, handlerData.get(), cHandler, &handlerId);
    ThrowOnError(returnCode);

    _errorFrameTransmitHandlers.emplace(static_cast<SilKit::Util::HandlerId>(handlerId), std::move(handlerData));

    return static_cast<SilKit::Services::HandlerId>(handlerId);
}

void CanController::ExperimentalRemoveErrorFrameTransmitHandler(SilKit::Util::HandlerId handlerId)
{
    const auto returnCode = SilKit_Experimental_CanController_RemoveErrorFrameTransmitHandler(
        _canController, static_cast<SilKit_HandlerId>(handlerId));
    ThrowOnError(returnCode);

    _errorFrameTransmitHandlers.erase(handlerId);
}

auto CanController::ExperimentalAddFrameWithChecksumsHandler(
    SilKit::Experimental::Services::Can::CanFrameWithChecksumsHandler handler,
    SilKit::Services::DirectionMask directionMask) -> SilKit::Util::HandlerId
{
    using SilKit::Experimental::Services::Can::CanFrameWithChecksumsHandler;

    const auto cHandler = [](void* context, SilKit_CanController* controller,
                             SilKit_Experimental_CanFrameEventWithChecksums* cEvent) {
        SILKIT_UNUSED_ARG(controller);

        SilKit::Experimental::Services::Can::CanFrameEventWithChecksums event{};
        const SilKit_CanFrameEvent* frameEvent = cEvent->frameEvent;
        event.frameEvent.timestamp = std::chrono::nanoseconds{frameEvent->timestamp};
        event.frameEvent.frame.canId = frameEvent->frame->id;
        event.frameEvent.frame.flags = frameEvent->frame->flags;
        event.frameEvent.frame.dlc = frameEvent->frame->dlc;
        event.frameEvent.frame.sdt = frameEvent->frame->sdt;
        event.frameEvent.frame.vcid = frameEvent->frame->vcid;
        event.frameEvent.frame.af = frameEvent->frame->af;
        event.frameEvent.frame.dataField = SilKit::Util::ToSpan(frameEvent->frame->data);
        event.frameEvent.direction = static_cast<SilKit::Services::TransmitDirection>(frameEvent->direction);
        event.frameEvent.userContext = frameEvent->userContext;
        event.checksums.crc = cEvent->crc;
        event.checksums.pcrc = cEvent->pcrc;
        event.checksums.sbc = cEvent->sbc;
        event.checksums.sbcParity = cEvent->sbcParity;
        event.checksums.fcp = cEvent->fcp;
        event.checksums.validFields = cEvent->validFields;

        const auto data = static_cast<HandlerData<CanFrameWithChecksumsHandler>*>(context);
        data->handler(data->controller, event);
    };

    SilKit_HandlerId handlerId;

    auto handlerData = std::make_unique<HandlerData<CanFrameWithChecksumsHandler>>();
    handlerData->controller = this;
    handlerData->handler = std::move(handler);

    const auto returnCode = SilKit_Experimental_CanController_AddFrameWithChecksumsHandler(
        _canController, handlerData.get(), cHandler, static_cast<SilKit_Direction>(directionMask), &handlerId);
    ThrowOnError(returnCode);

    _frameWithChecksumsHandlers.emplace(static_cast<SilKit::Util::HandlerId>(handlerId), std::move(handlerData));

    return static_cast<SilKit::Services::HandlerId>(handlerId);
}

void CanController::ExperimentalRemoveFrameWithChecksumsHandler(SilKit::Util::HandlerId handlerId)
{
    const auto returnCode = SilKit_Experimental_CanController_RemoveFrameWithChecksumsHandler(
        _canController, static_cast<SilKit_HandlerId>(handlerId));
    ThrowOnError(returnCode);

    _frameWithChecksumsHandlers.erase(handlerId);
}

} // namespace Can
} // namespace Services
} // namespace Impl
DETAIL_SILKIT_DETAIL_VN_NAMESPACE_CLOSE
} // namespace SilKit
