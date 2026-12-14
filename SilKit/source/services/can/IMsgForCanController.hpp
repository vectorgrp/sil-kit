// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include "silkit/services/can/CanDatatypes.hpp"

#include "core/internal/IReceiver.hpp"
#include "core/internal/ISender.hpp"
#include "wire/can/WireCanMessages.hpp"

namespace SilKit {
namespace Services {
namespace Can {

/*! \brief IMsgForCanController interface
 *
 *  Used by the Participant, implemented by the CanController
 */
class IMsgForCanController
    : public Core::IReceiver<WireCanFrameEvent, CanFrameTransmitEvent, CanControllerStatus, WireCanErrorFrameEvent,
                             WireCanErrorCountersChangeEvent, WireCanErrorFrameTransmitEvent>
    , public Core::ISender<WireCanFrameEvent, CanConfigureBaudrate, CanSetControllerMode, CanConfigureTransmitQueue,
                           WireCanErrorFrameRequest>
{
};

} // namespace Can
} // namespace Services
} // namespace SilKit
