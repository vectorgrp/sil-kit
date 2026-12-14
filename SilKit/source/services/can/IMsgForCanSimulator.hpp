// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include "core/internal/IReceiver.hpp"
#include "core/internal/ISender.hpp"
#include "core/internal/IServiceEndpoint.hpp"
#include "wire/can/WireCanMessages.hpp"

#include "silkit/services/can/CanDatatypes.hpp"

namespace SilKit {
namespace Services {
namespace Can {

/*! \brief IMsgForCanSimulator interface
 *
 *  Used by the Participant
 */
class IMsgForCanSimulator
    : public Core::IReceiver<WireCanFrameEvent, CanConfigureBaudrate, CanSetControllerMode, CanConfigureTransmitQueue,
                             WireCanErrorFrameRequest>
    , public Core::ISender<WireCanFrameEvent, CanFrameTransmitEvent, CanControllerStatus, WireCanErrorFrameEvent,
                           WireCanErrorCountersChangeEvent, WireCanErrorFrameTransmitEvent>
{
public:
    ~IMsgForCanSimulator() = default;
};

} // namespace Can
} // namespace Services
} // namespace SilKit
