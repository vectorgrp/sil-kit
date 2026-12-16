// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "services/can/CanDatatypesUtils.hpp"

namespace SilKit {
namespace Services {
namespace Can {

bool operator==(const CanFrame& lhs, const CanFrame& rhs)
{
    return lhs.canId == rhs.canId && lhs.flags == rhs.flags && lhs.dlc == rhs.dlc && lhs.sdt == rhs.sdt
           && lhs.vcid == rhs.vcid && lhs.af == rhs.af && Util::ItemsAreEqual(lhs.dataField, rhs.dataField);
}

bool operator==(const CanFrameEvent& lhs, const CanFrameEvent& rhs)
{
    return lhs.timestamp == rhs.timestamp && lhs.frame == rhs.frame && lhs.userContext == rhs.userContext;
    ;
}

bool operator==(const CanFrameTransmitEvent& lhs, const CanFrameTransmitEvent& rhs)
{
    return lhs.status == rhs.status && lhs.userContext == rhs.userContext;
}

bool operator==(const CanSetControllerMode& lhs, const CanSetControllerMode& rhs)
{
    return lhs.mode == rhs.mode && lhs.flags.cancelTransmitRequests == rhs.flags.cancelTransmitRequests
           && lhs.flags.resetErrorHandling == rhs.flags.resetErrorHandling;
}

bool operator==(const CanConfigureBaudrate& lhs, const CanConfigureBaudrate& rhs)
{
    return lhs.baudRate == rhs.baudRate && lhs.fdBaudRate == rhs.fdBaudRate;
}

bool operator==(const CanStateChangeEvent& lhs, const CanStateChangeEvent& rhs)
{
    return lhs.timestamp == rhs.timestamp && lhs.state == rhs.state;
}

bool operator==(const CanErrorStateChangeEvent& lhs, const CanErrorStateChangeEvent& rhs)
{
    return lhs.timestamp == rhs.timestamp && lhs.errorState == rhs.errorState;
}

bool operator==(const WireCanFrameEvent& lhs, const WireCanFrameEvent& rhs)
{
    return ToCanFrameEvent(lhs) == ToCanFrameEvent(rhs) && lhs.maxTransmitAttempts == rhs.maxTransmitAttempts
           && lhs.checksums == rhs.checksums;
}

bool operator==(const WireCanErrorFrameEvent& lhs, const WireCanErrorFrameEvent& rhs)
{
    return ToCanErrorFrameEvent(lhs) == ToCanErrorFrameEvent(rhs);
}

bool operator==(const WireCanErrorFrameRequest& lhs, const WireCanErrorFrameRequest& rhs)
{
    return lhs.errorFrame == rhs.errorFrame && lhs.userContext == rhs.userContext;
}

} // namespace Can
} // namespace Services
} // namespace SilKit

namespace SilKit {
namespace Experimental {
namespace Services {
namespace Can {

bool operator==(const CanErrorFrameEvent& lhs, const CanErrorFrameEvent& rhs)
{
    return lhs.timestamp == rhs.timestamp && lhs.errorType == rhs.errorType && lhs.direction == rhs.direction
           && lhs.errorBitPosition == rhs.errorBitPosition && lhs.errorBitsDominant == rhs.errorBitsDominant
           && lhs.errorBitsRecessive == rhs.errorBitsRecessive && lhs.errorSide == rhs.errorSide
           && lhs.affectedFrame == rhs.affectedFrame;
}

bool operator==(const CanErrorFrameRequest& lhs, const CanErrorFrameRequest& rhs)
{
    return lhs.errorType == rhs.errorType && lhs.errorSide == rhs.errorSide
           && lhs.errorBitPosition == rhs.errorBitPosition && lhs.errorBitsDominant == rhs.errorBitsDominant
           && lhs.errorBitsRecessive == rhs.errorBitsRecessive;
}

bool operator==(const CanFrameChecksums& lhs, const CanFrameChecksums& rhs)
{
    return lhs.crc == rhs.crc && lhs.pcrc == rhs.pcrc && lhs.sbc == rhs.sbc && lhs.sbcParity == rhs.sbcParity
           && lhs.fcp == rhs.fcp && lhs.validFields == rhs.validFields;
}

bool operator==(const CanFrameEventWithChecksums& lhs, const CanFrameEventWithChecksums& rhs)
{
    return lhs.frameEvent == rhs.frameEvent && lhs.checksums == rhs.checksums;
}

bool operator==(const CanErrorFrameTransmitEvent& lhs, const CanErrorFrameTransmitEvent& rhs)
{
    return lhs.timestamp == rhs.timestamp && lhs.status == rhs.status && lhs.userContext == rhs.userContext;
}

bool operator==(const CanErrorCountersChangeEvent& lhs, const CanErrorCountersChangeEvent& rhs)
{
    return lhs.timestamp == rhs.timestamp && lhs.transmitErrorCount == rhs.transmitErrorCount
           && lhs.receiveErrorCount == rhs.receiveErrorCount && lhs.lastTransmitErrorCount == rhs.lastTransmitErrorCount
           && lhs.lastReceiveErrorCount == rhs.lastReceiveErrorCount;
}

bool operator==(const CanTransmitQueueConfiguration& lhs, const CanTransmitQueueConfiguration& rhs)
{
    return lhs.mode == rhs.mode && lhs.limit == rhs.limit;
}

} // namespace Can
} // namespace Services
} // namespace Experimental
} // namespace SilKit
