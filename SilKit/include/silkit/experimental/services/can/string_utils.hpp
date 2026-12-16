// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include <ostream>
#include <sstream>
#include <string>

#include "silkit/participant/exception.hpp"
#include "silkit/services/string_utils.hpp"
#include "silkit/experimental/services/can/CanDatatypesExtensions.hpp"

namespace SilKit {
namespace Experimental {
namespace Services {
namespace Can {

inline std::string to_string(CanErrorType errorType);
inline std::string to_string(CanErrorSide errorSide);
inline std::string to_string(CanTransmitQueueMode mode);
inline std::string to_string(const CanErrorFrameEvent& event);
inline std::string to_string(const CanErrorCountersChangeEvent& event);
inline std::string to_string(const CanErrorFrameRequest& request);
inline std::string to_string(const CanErrorFrameTransmitEvent& event);
inline std::string to_string(const CanFrameChecksums& checksums);
inline std::string to_string(const CanFrameEventWithChecksums& event);
inline std::string to_string(const CanTransmitOptions& options);
inline std::string to_string(const CanTransmitQueueConfiguration& configuration);

inline std::ostream& operator<<(std::ostream& out, CanErrorType errorType);
inline std::ostream& operator<<(std::ostream& out, CanErrorSide errorSide);
inline std::ostream& operator<<(std::ostream& out, CanTransmitQueueMode mode);
inline std::ostream& operator<<(std::ostream& out, const CanErrorFrameEvent& event);
inline std::ostream& operator<<(std::ostream& out, const CanErrorCountersChangeEvent& event);
inline std::ostream& operator<<(std::ostream& out, const CanErrorFrameRequest& request);
inline std::ostream& operator<<(std::ostream& out, const CanErrorFrameTransmitEvent& event);
inline std::ostream& operator<<(std::ostream& out, const CanFrameChecksums& checksums);
inline std::ostream& operator<<(std::ostream& out, const CanFrameEventWithChecksums& event);
inline std::ostream& operator<<(std::ostream& out, const CanTransmitOptions& options);
inline std::ostream& operator<<(std::ostream& out, const CanTransmitQueueConfiguration& configuration);

// ================================================================================
//  Inline Implementations
// ================================================================================

std::string to_string(CanErrorType errorType)
{
    switch (errorType)
    {
    case CanErrorType::Undefined:
        return "Undefined";
    case CanErrorType::BitError:
        return "BitError";
    case CanErrorType::StuffError:
        return "StuffError";
    case CanErrorType::CrcError:
        return "CrcError";
    case CanErrorType::FormError:
        return "FormError";
    case CanErrorType::AckError:
        return "AckError";
    }
    throw SilKit::TypeConversionError{};
}

std::string to_string(CanErrorSide errorSide)
{
    switch (errorSide)
    {
    case CanErrorSide::Undefined:
        return "Undefined";
    case CanErrorSide::Tx:
        return "Tx";
    case CanErrorSide::Rx:
        return "Rx";
    }
    throw SilKit::TypeConversionError{};
}

std::string to_string(CanTransmitQueueMode mode)
{
    switch (mode)
    {
    case CanTransmitQueueMode::PriorityByCanId:
        return "PriorityByCanId";
    case CanTransmitQueueMode::Fifo:
        return "Fifo";
    }
    throw SilKit::TypeConversionError{};
}

std::string to_string(const CanErrorFrameEvent& event)
{
    std::stringstream out;
    out << event;
    return out.str();
}

std::string to_string(const CanErrorFrameRequest& request)
{
    std::stringstream out;
    out << request;
    return out.str();
}

std::string to_string(const CanErrorFrameTransmitEvent& event)
{
    std::stringstream out;
    out << event;
    return out.str();
}

std::string to_string(const CanFrameChecksums& checksums)
{
    std::stringstream out;
    out << checksums;
    return out.str();
}

std::string to_string(const CanFrameEventWithChecksums& event)
{
    std::stringstream out;
    out << event;
    return out.str();
}

std::string to_string(const CanErrorCountersChangeEvent& event)
{
    std::stringstream out;
    out << event;
    return out.str();
}

std::string to_string(const CanTransmitOptions& options)
{
    std::stringstream out;
    out << options;
    return out.str();
}

std::string to_string(const CanTransmitQueueConfiguration& configuration)
{
    std::stringstream out;
    out << configuration;
    return out.str();
}

std::ostream& operator<<(std::ostream& out, CanErrorType errorType)
{
    try
    {
        return out << to_string(errorType);
    }
    catch (const SilKit::TypeConversionError&)
    {
        return out << "CanErrorType{" << static_cast<uint32_t>(errorType) << "}";
    }
}

std::ostream& operator<<(std::ostream& out, CanErrorSide errorSide)
{
    try
    {
        return out << to_string(errorSide);
    }
    catch (const SilKit::TypeConversionError&)
    {
        return out << "CanErrorSide{" << static_cast<uint32_t>(errorSide) << "}";
    }
}

std::ostream& operator<<(std::ostream& out, CanTransmitQueueMode mode)
{
    try
    {
        return out << to_string(mode);
    }
    catch (const SilKit::TypeConversionError&)
    {
        return out << "CanTransmitQueueMode{" << static_cast<uint32_t>(mode) << "}";
    }
}

std::ostream& operator<<(std::ostream& out, const CanErrorFrameEvent& event)
{
    auto timestamp = std::chrono::duration_cast<std::chrono::duration<double, std::milli>>(event.timestamp);
    return out << "can::CanErrorFrameEvent{" << event.errorType << ", " << event.direction
               << ", side=" << event.errorSide << ", bitPosition=" << event.errorBitPosition
               << ", dominant=" << event.errorBitsDominant << ", recessive=" << event.errorBitsRecessive
               << ", affectedCanId=" << event.affectedFrame.canId << " @" << timestamp.count() << "ms}";
}

std::ostream& operator<<(std::ostream& out, const CanErrorFrameRequest& request)
{
    return out << "can::CanErrorFrameRequest{" << request.errorType << ", side=" << request.errorSide
               << ", bitPosition=" << request.errorBitPosition << ", dominant=" << request.errorBitsDominant
               << ", recessive=" << request.errorBitsRecessive << "}";
}

std::ostream& operator<<(std::ostream& out, const CanErrorFrameTransmitEvent& event)
{
    auto timestamp = std::chrono::duration_cast<std::chrono::duration<double, std::milli>>(event.timestamp);
    return out << "can::CanErrorFrameTransmitEvent{" << event.status << ", userContext=" << event.userContext << " @"
               << timestamp.count() << "ms}";
}

std::ostream& operator<<(std::ostream& out, const CanFrameChecksums& checksums)
{
    // Only the fields that were calculated are printed
    out << "can::CanFrameChecksums{";
    const char* separator = "";
    if (checksums.IsValid(CanChecksumField::Crc))
    {
        out << separator << "crc=0x" << std::hex << checksums.crc << std::dec;
        separator = ", ";
    }
    if (checksums.IsValid(CanChecksumField::Pcrc))
    {
        out << separator << "pcrc=0x" << std::hex << checksums.pcrc << std::dec;
        separator = ", ";
    }
    if (checksums.IsValid(CanChecksumField::Sbc))
    {
        out << separator << "sbc=0x" << std::hex << static_cast<uint32_t>(checksums.sbc) << std::dec;
        separator = ", ";
    }
    if (checksums.IsValid(CanChecksumField::SbcParity))
    {
        out << separator << "sbcParity=" << static_cast<uint32_t>(checksums.sbcParity);
        separator = ", ";
    }
    if (checksums.IsValid(CanChecksumField::Fcp))
    {
        out << separator << "fcp=0x" << std::hex << static_cast<uint32_t>(checksums.fcp) << std::dec;
    }
    return out << "}";
}

std::ostream& operator<<(std::ostream& out, const CanFrameEventWithChecksums& event)
{
    return out << event.frameEvent << " " << event.checksums;
}

std::ostream& operator<<(std::ostream& out, const CanErrorCountersChangeEvent& event)
{
    auto timestamp = std::chrono::duration_cast<std::chrono::duration<double, std::milli>>(event.timestamp);
    return out << "can::CanErrorCountersChangeEvent{TEC=" << event.lastTransmitErrorCount << "->"
               << event.transmitErrorCount << ", REC=" << event.lastReceiveErrorCount << "->" << event.receiveErrorCount
               << " @" << timestamp.count() << "ms}";
}

std::ostream& operator<<(std::ostream& out, const CanTransmitOptions& options)
{
    return out << "can::CanTransmitOptions{maxTransmitAttempts=" << options.maxTransmitAttempts << "}";
}

std::ostream& operator<<(std::ostream& out, const CanTransmitQueueConfiguration& configuration)
{
    return out << "can::CanTransmitQueueConfiguration{" << configuration.mode << ", limit=" << configuration.limit
               << "}";
}

} // namespace Can
} // namespace Services
} // namespace Experimental
} // namespace SilKit
