// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "silkit/services/can/CanDatatypes.hpp"

#include "core/internal/MessageBuffer.hpp"
#include "services/can/CanSerdes.hpp"

namespace SilKit {
namespace Services {
namespace Can {

static SilKit::Core::MessageBuffer& operator<<(SilKit::Core::MessageBuffer& buffer, const WireCanFrameEvent& msg)
{
    buffer << msg.timestamp << msg.frame.canId << msg.frame.flags << msg.frame.dlc << msg.frame.sdt << msg.frame.vcid
           << msg.frame.af << msg.frame.dataField << msg.direction << msg.userContext;
    // Appended after the original fields: older receivers ignore them. They are only written if they carry
    // information, so the frames of a simulation without network simulator keep their size.
    if (msg.maxTransmitAttempts != 0 || msg.checksums.validFields != 0)
    {
        buffer << msg.maxTransmitAttempts;
    }
    if (msg.checksums.validFields != 0)
    {
        buffer << msg.checksums.crc << msg.checksums.pcrc << msg.checksums.sbc << msg.checksums.sbcParity
               << msg.checksums.fcp << msg.checksums.validFields;
    }
    return buffer;
}

static SilKit::Core::MessageBuffer& operator>>(SilKit::Core::MessageBuffer& buffer, WireCanFrameEvent& msg)
{
    buffer >> msg.timestamp >> msg.frame.canId >> msg.frame.flags >> msg.frame.dlc >> msg.frame.sdt >> msg.frame.vcid
        >> msg.frame.af >> msg.frame.dataField >> msg.direction >> msg.userContext;
    // Absent if older senders don't append them, or if they carry no information
    msg.maxTransmitAttempts = 0;
    if (buffer.RemainingBytesLeft() >= sizeof(msg.maxTransmitAttempts))
    {
        buffer >> msg.maxTransmitAttempts;
    }
    msg.checksums = {};
    constexpr auto checksumsSize = sizeof(msg.checksums.crc) + sizeof(msg.checksums.pcrc) + sizeof(msg.checksums.sbc)
                                   + sizeof(msg.checksums.sbcParity) + sizeof(msg.checksums.fcp)
                                   + sizeof(msg.checksums.validFields);
    if (buffer.RemainingBytesLeft() >= checksumsSize)
    {
        buffer >> msg.checksums.crc >> msg.checksums.pcrc >> msg.checksums.sbc >> msg.checksums.sbcParity
            >> msg.checksums.fcp >> msg.checksums.validFields;
    }
    return buffer;
}

static SilKit::Core::MessageBuffer& operator<<(SilKit::Core::MessageBuffer& buffer, const WireCanErrorFrameEvent& msg)
{
    buffer << msg.timestamp << msg.errorType << msg.direction << msg.errorBitPosition << msg.errorBitsDominant
           << msg.errorBitsRecessive << msg.errorSide << msg.affectedFrame.canId << msg.affectedFrame.flags
           << msg.affectedFrame.dlc << msg.affectedFrame.sdt << msg.affectedFrame.vcid << msg.affectedFrame.af
           << msg.affectedFrame.dataField;
    return buffer;
}

static SilKit::Core::MessageBuffer& operator>>(SilKit::Core::MessageBuffer& buffer, WireCanErrorFrameEvent& msg)
{
    buffer >> msg.timestamp >> msg.errorType >> msg.direction >> msg.errorBitPosition >> msg.errorBitsDominant
        >> msg.errorBitsRecessive >> msg.errorSide >> msg.affectedFrame.canId >> msg.affectedFrame.flags
        >> msg.affectedFrame.dlc >> msg.affectedFrame.sdt >> msg.affectedFrame.vcid >> msg.affectedFrame.af
        >> msg.affectedFrame.dataField;
    return buffer;
}

static SilKit::Core::MessageBuffer& operator<<(SilKit::Core::MessageBuffer& buffer, const WireCanErrorFrameRequest& msg)
{
    buffer << msg.errorFrame.errorType << msg.errorFrame.errorSide << msg.errorFrame.errorBitPosition
           << msg.errorFrame.errorBitsDominant << msg.errorFrame.errorBitsRecessive << msg.userContext;
    return buffer;
}

static SilKit::Core::MessageBuffer& operator>>(SilKit::Core::MessageBuffer& buffer, WireCanErrorFrameRequest& msg)
{
    buffer >> msg.errorFrame.errorType >> msg.errorFrame.errorSide >> msg.errorFrame.errorBitPosition
        >> msg.errorFrame.errorBitsDominant >> msg.errorFrame.errorBitsRecessive >> msg.userContext;
    return buffer;
}

static SilKit::Core::MessageBuffer& operator<<(SilKit::Core::MessageBuffer& buffer, const CanFrameTransmitEvent& ack)
{
    buffer << ack.canId << ack.timestamp << ack.status << ack.userContext;
    return buffer;
}

static SilKit::Core::MessageBuffer& operator>>(SilKit::Core::MessageBuffer& buffer, CanFrameTransmitEvent& ack)
{
    buffer >> ack.canId >> ack.timestamp >> ack.status >> ack.userContext;
    return buffer;
}

static SilKit::Core::MessageBuffer& operator<<(SilKit::Core::MessageBuffer& buffer, const CanControllerStatus& msg)
{
    buffer << msg.timestamp << msg.controllerState << msg.errorState;
    return buffer;
}

static SilKit::Core::MessageBuffer& operator>>(SilKit::Core::MessageBuffer& buffer, CanControllerStatus& msg)
{
    buffer >> msg.timestamp >> msg.controllerState >> msg.errorState;
    return buffer;
}

static SilKit::Core::MessageBuffer& operator<<(SilKit::Core::MessageBuffer& buffer, const CanConfigureBaudrate& msg)
{
    buffer << msg.baudRate << msg.fdBaudRate << msg.xlBaudRate;
    return buffer;
}

static SilKit::Core::MessageBuffer& operator>>(SilKit::Core::MessageBuffer& buffer, CanConfigureBaudrate& msg)
{
    buffer >> msg.baudRate >> msg.fdBaudRate >> msg.xlBaudRate;
    return buffer;
}

static SilKit::Core::MessageBuffer& operator<<(SilKit::Core::MessageBuffer& buffer, const CanSetControllerMode& msg)
{
    buffer << *reinterpret_cast<const uint8_t*>(&msg.flags) << msg.mode;
    return buffer;
}

static SilKit::Core::MessageBuffer& operator>>(SilKit::Core::MessageBuffer& buffer, CanSetControllerMode& msg)
{
    uint8_t flags;
    buffer >> flags >> msg.mode;
    *reinterpret_cast<uint8_t*>(&msg.flags) = flags;
    return buffer;
}

using namespace SilKit::Core;
// when changing any of the datatypes, add transparent compatibility code here,
// based on the buffer.GetProtocolVersion()

//////////////////////////////////////////////////////////////////////
// Serialize
//////////////////////////////////////////////////////////////////////

void Serialize(MessageBuffer& buffer, const Services::Can::WireCanFrameEvent& msg)
{
    buffer << msg;
}

void Serialize(MessageBuffer& buffer, const Services::Can::CanFrameTransmitEvent& msg)
{
    buffer << msg;
}

void Serialize(MessageBuffer& buffer, const Services::Can::CanControllerStatus& msg)
{
    buffer << msg;
}

void Serialize(MessageBuffer& buffer, const Services::Can::CanConfigureBaudrate& msg)
{
    buffer << msg;
}

void Serialize(MessageBuffer& buffer, const Services::Can::CanSetControllerMode& msg)
{
    buffer << msg;
}

void Serialize(MessageBuffer& buffer, const Services::Can::WireCanErrorFrameEvent& msg)
{
    buffer << msg;
}

void Serialize(MessageBuffer& buffer, const Services::Can::WireCanErrorFrameRequest& msg)
{
    buffer << msg;
}

//////////////////////////////////////////////////////////////////////
// Deserialize
//////////////////////////////////////////////////////////////////////

void Deserialize(MessageBuffer& buffer, Services::Can::WireCanFrameEvent& out)
{
    buffer >> out;
}

void Deserialize(MessageBuffer& buffer, Services::Can::CanFrameTransmitEvent& out)
{
    buffer >> out;
}

void Deserialize(MessageBuffer& buffer, Services::Can::CanControllerStatus& out)
{
    buffer >> out;
}

void Deserialize(MessageBuffer& buffer, Services::Can::CanConfigureBaudrate& out)
{
    buffer >> out;
}

void Deserialize(MessageBuffer& buffer, Services::Can::CanSetControllerMode& out)
{
    buffer >> out;
}

void Deserialize(MessageBuffer& buffer, Services::Can::WireCanErrorFrameEvent& out)
{
    buffer >> out;
}

void Deserialize(MessageBuffer& buffer, Services::Can::WireCanErrorFrameRequest& out)
{
    buffer >> out;
}

} // namespace Can
} // namespace Services
} // namespace SilKit

// The experimental messages are found by argument-dependent lookup in the namespace of their types
namespace SilKit {
namespace Experimental {
namespace Services {
namespace Can {

using SilKit::Core::MessageBuffer;

static MessageBuffer& operator<<(MessageBuffer& buffer, const CanErrorFrameTransmitEvent& msg)
{
    buffer << msg.timestamp << msg.status << msg.userContext;
    return buffer;
}

static MessageBuffer& operator>>(MessageBuffer& buffer, CanErrorFrameTransmitEvent& msg)
{
    buffer >> msg.timestamp >> msg.status >> msg.userContext;
    return buffer;
}

static MessageBuffer& operator<<(MessageBuffer& buffer, const CanErrorCountersChangeEvent& msg)
{
    buffer << msg.timestamp << msg.transmitErrorCount << msg.receiveErrorCount << msg.lastTransmitErrorCount
           << msg.lastReceiveErrorCount;
    return buffer;
}

static MessageBuffer& operator>>(MessageBuffer& buffer, CanErrorCountersChangeEvent& msg)
{
    buffer >> msg.timestamp >> msg.transmitErrorCount >> msg.receiveErrorCount >> msg.lastTransmitErrorCount
        >> msg.lastReceiveErrorCount;
    return buffer;
}

static MessageBuffer& operator<<(MessageBuffer& buffer, const CanTransmitQueueConfiguration& msg)
{
    buffer << msg.mode << msg.limit;
    return buffer;
}

static MessageBuffer& operator>>(MessageBuffer& buffer, CanTransmitQueueConfiguration& msg)
{
    buffer >> msg.mode >> msg.limit;
    return buffer;
}

void Serialize(MessageBuffer& buffer, const CanErrorCountersChangeEvent& msg)
{
    buffer << msg;
}

void Serialize(MessageBuffer& buffer, const CanErrorFrameTransmitEvent& msg)
{
    buffer << msg;
}

void Serialize(MessageBuffer& buffer, const CanTransmitQueueConfiguration& msg)
{
    buffer << msg;
}

void Deserialize(MessageBuffer& buffer, CanErrorCountersChangeEvent& out)
{
    buffer >> out;
}

void Deserialize(MessageBuffer& buffer, CanErrorFrameTransmitEvent& out)
{
    buffer >> out;
}

void Deserialize(MessageBuffer& buffer, CanTransmitQueueConfiguration& out)
{
    buffer >> out;
}

} // namespace Can
} // namespace Services
} // namespace Experimental
} // namespace SilKit
