// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "experimental/services/can/CanControllerExtensionsImpl.hpp"

#include "silkit/participant/exception.hpp"

#include "services/can/ICanControllerExtensions.hpp"

namespace {

auto GetCanControllerExtensions(SilKit::Services::Can::ICanController* canController)
    -> SilKit::Services::Can::ICanControllerExtensions*
{
    auto canControllerExtensions = dynamic_cast<SilKit::Services::Can::ICanControllerExtensions*>(canController);
    if (canControllerExtensions == nullptr)
    {
        throw SilKit::SilKitError("canController is not a valid SilKit::Services::Can::ICanController*");
    }
    return canControllerExtensions;
}

} // namespace

namespace SilKit {
namespace Experimental {
namespace Services {
namespace Can {

auto AddErrorFrameHandlerImpl(SilKit::Services::Can::ICanController* canController,
                              SilKit::Experimental::Services::Can::CanErrorFrameHandler handler)
    -> SilKit::Util::HandlerId
{
    return GetCanControllerExtensions(canController)->AddErrorFrameHandler(std::move(handler));
}

void RemoveErrorFrameHandlerImpl(SilKit::Services::Can::ICanController* canController,
                                 SilKit::Util::HandlerId handlerId)
{
    GetCanControllerExtensions(canController)->RemoveErrorFrameHandler(handlerId);
}

auto AddErrorCountersChangeHandlerImpl(SilKit::Services::Can::ICanController* canController,
                                       SilKit::Experimental::Services::Can::CanErrorCountersChangeHandler handler)
    -> SilKit::Util::HandlerId
{
    return GetCanControllerExtensions(canController)->AddErrorCountersChangeHandler(std::move(handler));
}

void RemoveErrorCountersChangeHandlerImpl(SilKit::Services::Can::ICanController* canController,
                                          SilKit::Util::HandlerId handlerId)
{
    GetCanControllerExtensions(canController)->RemoveErrorCountersChangeHandler(handlerId);
}

void SendFrameImpl(SilKit::Services::Can::ICanController* canController, const SilKit::Services::Can::CanFrame& frame,
                   const SilKit::Experimental::Services::Can::CanTransmitOptions& transmitOptions, void* userContext)
{
    GetCanControllerExtensions(canController)->SendFrame(frame, transmitOptions, userContext);
}

void SetTransmitQueueConfigurationImpl(
    SilKit::Services::Can::ICanController* canController,
    const SilKit::Experimental::Services::Can::CanTransmitQueueConfiguration& configuration)
{
    GetCanControllerExtensions(canController)->SetTransmitQueueConfiguration(configuration);
}

auto GetErrorCountersImpl(SilKit::Services::Can::ICanController* canController)
    -> SilKit::Experimental::Services::Can::CanErrorCounters
{
    return GetCanControllerExtensions(canController)->GetErrorCounters();
}

void SendErrorFrameImpl(SilKit::Services::Can::ICanController* canController,
                        const SilKit::Experimental::Services::Can::CanErrorFrameRequest& errorFrame, void* userContext)
{
    GetCanControllerExtensions(canController)->SendErrorFrame(errorFrame, userContext);
}

auto AddErrorFrameTransmitHandlerImpl(SilKit::Services::Can::ICanController* canController,
                                      SilKit::Experimental::Services::Can::CanErrorFrameTransmitHandler handler)
    -> SilKit::Util::HandlerId
{
    return GetCanControllerExtensions(canController)->AddErrorFrameTransmitHandler(std::move(handler));
}

void RemoveErrorFrameTransmitHandlerImpl(SilKit::Services::Can::ICanController* canController,
                                         SilKit::Util::HandlerId handlerId)
{
    GetCanControllerExtensions(canController)->RemoveErrorFrameTransmitHandler(handlerId);
}

auto AddFrameWithChecksumsHandlerImpl(SilKit::Services::Can::ICanController* canController,
                                      SilKit::Experimental::Services::Can::CanFrameWithChecksumsHandler handler,
                                      SilKit::Services::DirectionMask directionMask) -> SilKit::Util::HandlerId
{
    return GetCanControllerExtensions(canController)->AddFrameWithChecksumsHandler(std::move(handler), directionMask);
}

void RemoveFrameWithChecksumsHandlerImpl(SilKit::Services::Can::ICanController* canController,
                                         SilKit::Util::HandlerId handlerId)
{
    GetCanControllerExtensions(canController)->RemoveFrameWithChecksumsHandler(handlerId);
}

} // namespace Can
} // namespace Services
} // namespace Experimental
} // namespace SilKit
