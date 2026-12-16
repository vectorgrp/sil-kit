// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include "silkit/services/can/ICanController.hpp"
#include "silkit/experimental/services/can/CanDatatypesExtensions.hpp"

namespace SilKit {
namespace Experimental {
namespace Services {
namespace Can {

auto AddErrorFrameHandlerImpl(SilKit::Services::Can::ICanController* canController,
                              SilKit::Experimental::Services::Can::CanErrorFrameHandler handler)
    -> SilKit::Util::HandlerId;

void RemoveErrorFrameHandlerImpl(SilKit::Services::Can::ICanController* canController,
                                 SilKit::Util::HandlerId handlerId);

auto AddErrorCountersChangeHandlerImpl(SilKit::Services::Can::ICanController* canController,
                                       SilKit::Experimental::Services::Can::CanErrorCountersChangeHandler handler)
    -> SilKit::Util::HandlerId;

void RemoveErrorCountersChangeHandlerImpl(SilKit::Services::Can::ICanController* canController,
                                          SilKit::Util::HandlerId handlerId);

void SendFrameImpl(SilKit::Services::Can::ICanController* canController, const SilKit::Services::Can::CanFrame& frame,
                   const SilKit::Experimental::Services::Can::CanTransmitOptions& transmitOptions, void* userContext);

void SetTransmitQueueConfigurationImpl(
    SilKit::Services::Can::ICanController* canController,
    const SilKit::Experimental::Services::Can::CanTransmitQueueConfiguration& configuration);

auto GetErrorCountersImpl(SilKit::Services::Can::ICanController* canController)
    -> SilKit::Experimental::Services::Can::CanErrorCounters;

void SendErrorFrameImpl(SilKit::Services::Can::ICanController* canController,
                        const SilKit::Experimental::Services::Can::CanErrorFrameRequest& errorFrame, void* userContext);

auto AddErrorFrameTransmitHandlerImpl(SilKit::Services::Can::ICanController* canController,
                                      SilKit::Experimental::Services::Can::CanErrorFrameTransmitHandler handler)
    -> SilKit::Util::HandlerId;

void RemoveErrorFrameTransmitHandlerImpl(SilKit::Services::Can::ICanController* canController,
                                         SilKit::Util::HandlerId handlerId);

auto AddFrameWithChecksumsHandlerImpl(SilKit::Services::Can::ICanController* canController,
                                      SilKit::Experimental::Services::Can::CanFrameWithChecksumsHandler handler,
                                      SilKit::Services::DirectionMask directionMask) -> SilKit::Util::HandlerId;

void RemoveFrameWithChecksumsHandlerImpl(SilKit::Services::Can::ICanController* canController,
                                         SilKit::Util::HandlerId handlerId);

} // namespace Can
} // namespace Services
} // namespace Experimental
} // namespace SilKit
