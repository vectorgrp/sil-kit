// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include "silkit/services/can/ICanController.hpp"
#include "silkit/experimental/services/can/CanDatatypesExtensions.hpp"

namespace SilKit {
namespace Services {
namespace Can {

//! Experimental features of the CAN controller, cf. silkit/experimental/services/can/CanControllerExtensions.hpp
class ICanControllerExtensions
{
public:
    virtual ~ICanControllerExtensions() = default;

    virtual auto AddErrorFrameHandler(SilKit::Experimental::Services::Can::CanErrorFrameHandler handler)
        -> SilKit::Util::HandlerId = 0;

    virtual void RemoveErrorFrameHandler(SilKit::Util::HandlerId handlerId) = 0;

    virtual auto AddErrorCountersChangeHandler(
        SilKit::Experimental::Services::Can::CanErrorCountersChangeHandler handler) -> SilKit::Util::HandlerId = 0;

    virtual void RemoveErrorCountersChangeHandler(SilKit::Util::HandlerId handlerId) = 0;

    virtual void SendFrame(const CanFrame& frame,
                           const SilKit::Experimental::Services::Can::CanTransmitOptions& transmitOptions,
                           void* userContext) = 0;

    virtual void SetTransmitQueueConfiguration(
        const SilKit::Experimental::Services::Can::CanTransmitQueueConfiguration& configuration) = 0;

    virtual auto GetErrorCounters() const -> SilKit::Experimental::Services::Can::CanErrorCounters = 0;

    virtual void SendErrorFrame(const SilKit::Experimental::Services::Can::CanErrorFrameRequest& errorFrame,
                                void* userContext) = 0;

    virtual auto AddErrorFrameTransmitHandler(SilKit::Experimental::Services::Can::CanErrorFrameTransmitHandler handler)
        -> SilKit::Util::HandlerId = 0;

    virtual void RemoveErrorFrameTransmitHandler(SilKit::Util::HandlerId handlerId) = 0;

    virtual auto AddFrameWithChecksumsHandler(SilKit::Experimental::Services::Can::CanFrameWithChecksumsHandler handler,
                                              DirectionMask directionMask) -> SilKit::Util::HandlerId = 0;

    virtual void RemoveFrameWithChecksumsHandler(SilKit::Util::HandlerId handlerId) = 0;
};

} // namespace Can
} // namespace Services
} // namespace SilKit
