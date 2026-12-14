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

} // namespace Can
} // namespace Services
} // namespace Experimental
} // namespace SilKit
