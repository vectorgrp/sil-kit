// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include "silkit/services/can/CanDatatypes.hpp"

#include "wire/can/WireCanMessages.hpp"

namespace SilKit {
namespace Services {
namespace Can {

bool operator==(const CanFrame& lhs, const CanFrame& rhs);
bool operator==(const CanFrameEvent& lhs, const CanFrameEvent& rhs);
bool operator==(const CanFrameTransmitEvent& lhs, const CanFrameTransmitEvent& rhs);
bool operator==(const CanStateChangeEvent& lhs, const CanStateChangeEvent& rhs);
bool operator==(const CanErrorStateChangeEvent& lhs, const CanErrorStateChangeEvent& rhs);

bool operator==(const WireCanFrameEvent& lhs, const WireCanFrameEvent& rhs);
bool operator==(const WireCanErrorFrameEvent& lhs, const WireCanErrorFrameEvent& rhs);
bool operator==(const WireCanErrorFrameRequest& lhs, const WireCanErrorFrameRequest& rhs);

bool operator==(const CanSetControllerMode& lhs, const CanSetControllerMode& rhs);
bool operator==(const CanConfigureBaudrate& lhs, const CanConfigureBaudrate& rhs);

} // namespace Can
} // namespace Services
} // namespace SilKit

namespace SilKit {
namespace Experimental {
namespace Services {
namespace Can {

bool operator==(const CanErrorFrameEvent& lhs, const CanErrorFrameEvent& rhs);
bool operator==(const CanErrorCountersChangeEvent& lhs, const CanErrorCountersChangeEvent& rhs);
bool operator==(const CanErrorFrameRequest& lhs, const CanErrorFrameRequest& rhs);
bool operator==(const CanErrorFrameTransmitEvent& lhs, const CanErrorFrameTransmitEvent& rhs);
bool operator==(const CanFrameChecksums& lhs, const CanFrameChecksums& rhs);
bool operator==(const CanFrameEventWithChecksums& lhs, const CanFrameEventWithChecksums& rhs);
bool operator==(const CanTransmitQueueConfiguration& lhs, const CanTransmitQueueConfiguration& rhs);

} // namespace Can
} // namespace Services
} // namespace Experimental
} // namespace SilKit
