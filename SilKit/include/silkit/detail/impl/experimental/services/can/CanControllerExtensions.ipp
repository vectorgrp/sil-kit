// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include "silkit/capi/Can.h"

#include "silkit/detail/impl/services/can/CanController.hpp"


namespace SilKit {
DETAIL_SILKIT_DETAIL_VN_NAMESPACE_BEGIN
namespace Experimental {
namespace Services {
namespace Can {

auto AddErrorFrameHandler(SilKit::Services::Can::ICanController* cppICanController,
                          SilKit::Experimental::Services::Can::CanErrorFrameHandler handler) -> SilKit::Util::HandlerId
{
    auto& cppCanController = dynamic_cast<Impl::Services::Can::CanController&>(*cppICanController);

    return cppCanController.ExperimentalAddErrorFrameHandler(std::move(handler));
}

void RemoveErrorFrameHandler(SilKit::Services::Can::ICanController* cppICanController,
                             SilKit::Util::HandlerId handlerId)
{
    auto& cppCanController = dynamic_cast<Impl::Services::Can::CanController&>(*cppICanController);

    cppCanController.ExperimentalRemoveErrorFrameHandler(handlerId);
}

auto AddErrorCountersChangeHandler(SilKit::Services::Can::ICanController* cppICanController,
                                   SilKit::Experimental::Services::Can::CanErrorCountersChangeHandler handler)
    -> SilKit::Util::HandlerId
{
    auto& cppCanController = dynamic_cast<Impl::Services::Can::CanController&>(*cppICanController);

    return cppCanController.ExperimentalAddErrorCountersChangeHandler(std::move(handler));
}

void RemoveErrorCountersChangeHandler(SilKit::Services::Can::ICanController* cppICanController,
                                      SilKit::Util::HandlerId handlerId)
{
    auto& cppCanController = dynamic_cast<Impl::Services::Can::CanController&>(*cppICanController);

    cppCanController.ExperimentalRemoveErrorCountersChangeHandler(handlerId);
}

void SendFrame(SilKit::Services::Can::ICanController* cppICanController, const SilKit::Services::Can::CanFrame& frame,
               const SilKit::Experimental::Services::Can::CanTransmitOptions& transmitOptions, void* userContext)
{
    auto& cppCanController = dynamic_cast<Impl::Services::Can::CanController&>(*cppICanController);

    cppCanController.ExperimentalSendFrame(frame, transmitOptions, userContext);
}

void SetTransmitQueueConfiguration(
    SilKit::Services::Can::ICanController* cppICanController,
    const SilKit::Experimental::Services::Can::CanTransmitQueueConfiguration& configuration)
{
    auto& cppCanController = dynamic_cast<Impl::Services::Can::CanController&>(*cppICanController);

    cppCanController.ExperimentalSetTransmitQueueConfiguration(configuration);
}

auto GetErrorCounters(SilKit::Services::Can::ICanController* cppICanController)
    -> SilKit::Experimental::Services::Can::CanErrorCounters
{
    auto& cppCanController = dynamic_cast<Impl::Services::Can::CanController&>(*cppICanController);

    return cppCanController.ExperimentalGetErrorCounters();
}

void SendErrorFrame(SilKit::Services::Can::ICanController* cppICanController,
                    const SilKit::Experimental::Services::Can::CanErrorFrameRequest& errorFrame, void* userContext)
{
    auto& cppCanController = dynamic_cast<Impl::Services::Can::CanController&>(*cppICanController);

    cppCanController.ExperimentalSendErrorFrame(errorFrame, userContext);
}

auto AddErrorFrameTransmitHandler(SilKit::Services::Can::ICanController* cppICanController,
                                  SilKit::Experimental::Services::Can::CanErrorFrameTransmitHandler handler)
    -> SilKit::Util::HandlerId
{
    auto& cppCanController = dynamic_cast<Impl::Services::Can::CanController&>(*cppICanController);

    return cppCanController.ExperimentalAddErrorFrameTransmitHandler(std::move(handler));
}

void RemoveErrorFrameTransmitHandler(SilKit::Services::Can::ICanController* cppICanController,
                                     SilKit::Util::HandlerId handlerId)
{
    auto& cppCanController = dynamic_cast<Impl::Services::Can::CanController&>(*cppICanController);

    cppCanController.ExperimentalRemoveErrorFrameTransmitHandler(handlerId);
}

auto AddFrameWithChecksumsHandler(SilKit::Services::Can::ICanController* cppICanController,
                                  SilKit::Experimental::Services::Can::CanFrameWithChecksumsHandler handler,
                                  SilKit::Services::DirectionMask directionMask) -> SilKit::Util::HandlerId
{
    auto& cppCanController = dynamic_cast<Impl::Services::Can::CanController&>(*cppICanController);

    return cppCanController.ExperimentalAddFrameWithChecksumsHandler(std::move(handler), directionMask);
}

void RemoveFrameWithChecksumsHandler(SilKit::Services::Can::ICanController* cppICanController,
                                     SilKit::Util::HandlerId handlerId)
{
    auto& cppCanController = dynamic_cast<Impl::Services::Can::CanController&>(*cppICanController);

    cppCanController.ExperimentalRemoveFrameWithChecksumsHandler(handlerId);
}

} // namespace Can
} // namespace Services
} // namespace Experimental
DETAIL_SILKIT_DETAIL_VN_NAMESPACE_CLOSE
} // namespace SilKit


namespace SilKit {
namespace Experimental {
namespace Services {
namespace Can {
using SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Experimental::Services::Can::AddErrorFrameHandler;
using SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Experimental::Services::Can::RemoveErrorFrameHandler;
using SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Experimental::Services::Can::AddErrorCountersChangeHandler;
using SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Experimental::Services::Can::RemoveErrorCountersChangeHandler;
using SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Experimental::Services::Can::SendFrame;
using SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Experimental::Services::Can::SetTransmitQueueConfiguration;
using SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Experimental::Services::Can::GetErrorCounters;
using SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Experimental::Services::Can::SendErrorFrame;
using SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Experimental::Services::Can::AddErrorFrameTransmitHandler;
using SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Experimental::Services::Can::RemoveErrorFrameTransmitHandler;
using SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Experimental::Services::Can::AddFrameWithChecksumsHandler;
using SilKit::DETAIL_SILKIT_DETAIL_NAMESPACE_NAME::Experimental::Services::Can::RemoveFrameWithChecksumsHandler;
} // namespace Can
} // namespace Services
} // namespace Experimental
} // namespace SilKit
