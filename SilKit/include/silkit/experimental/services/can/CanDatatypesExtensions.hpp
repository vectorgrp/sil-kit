// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include <chrono>
#include <cstdint>

#include "silkit/capi/Can.h"
#include "silkit/services/can/ICanController.hpp"
#include "silkit/services/datatypes.hpp"

namespace SilKit {
namespace Experimental {
namespace Services {
namespace Can {

/*! \brief Kind of a CAN error, according to ISO 11898-1
 */
enum class CanErrorType : SilKit_Experimental_CanErrorType
{
    Undefined = SilKit_Experimental_CanErrorType_Undefined, //!< The error is not specified
    BitError =
        SilKit_Experimental_CanErrorType_BitError, //!< A node transmits a bit but sees a different level on the bus
    StuffError = SilKit_Experimental_CanErrorType_StuffError, //!< More than five consecutive bits of the same level
    CrcError = SilKit_Experimental_CanErrorType_CrcError, //!< A receiver calculates a CRC that does not match the frame
    FormError = SilKit_Experimental_CanErrorType_FormError, //!< A fixed-form bit field contains an illegal bit
    AckError =
        SilKit_Experimental_CanErrorType_AckError, //!< The transmitter does not see a dominant bit in the ACK slot
};

/*! \brief The side of a frame transmission that sent an error flag
 */
enum class CanErrorSide : SilKit_Experimental_CanErrorSide
{
    Undefined = SilKit_Experimental_CanErrorSide_Undefined, //!< The side is not specified
    Tx = SilKit_Experimental_CanErrorSide_Tx,               //!< The transmitter of the affected frame
    Rx = SilKit_Experimental_CanErrorSide_Rx,               //!< A receiver of the affected frame
};

/*! \brief An error frame on the CAN bus, seen by a CAN controller
 *
 * Reported by a network simulator, or for the error frames requested with \ref SendErrorFrame without one.
 * Cf., \ref AddErrorFrameHandler
 */
struct CanErrorFrameEvent
{
    std::chrono::nanoseconds timestamp; //!< Time of the error frame
    CanErrorType errorType;             //!< The error that caused the error frame
    //! TX if this controller transmitted the error flag, RX if another controller did
    SilKit::Services::TransmitDirection direction;
    uint16_t errorBitPosition; //!< Position of the erroneous bit, counted from the start of frame, including stuff bits
    uint16_t errorBitsDominant;  //!< Number of dominant bits of the error flag
    uint16_t errorBitsRecessive; //!< Number of recessive bits of the error delimiter
    //! Whether the transmitter or a receiver of the affected frame sent the error flag
    CanErrorSide errorSide;
    /*! The frame the error occurred on. All fields are 0 and the data field is empty if the error is not tied to a
     *  frame. The data field is only valid during the callback. */
    SilKit::Services::Can::CanFrame affectedFrame;
};

/*! \brief A request to transmit an error frame, like CAPL's output(errorFrame)
 *
 * The error frame is reported to the other controllers with these values, by a network simulator, or directly
 * without one. Cf., \ref SendErrorFrame
 */
struct CanErrorFrameRequest
{
    CanErrorType errorType{CanErrorType::Undefined}; //!< The error to report
    CanErrorSide errorSide{CanErrorSide::Undefined}; //!< The side to report
    //! Position of the erroneous bit to report, counted from the start of frame, including stuff bits
    uint16_t errorBitPosition{0};
    uint16_t errorBitsDominant{0};  //!< Number of dominant bits of the error flag
    uint16_t errorBitsRecessive{0}; //!< Number of recessive bits of the error delimiter
};

/*! \brief The result of a request to transmit an error frame
 *
 * Reported by a network simulator, or directly without one. Cf., \ref AddErrorFrameTransmitHandler
 */
struct CanErrorFrameTransmitEvent
{
    std::chrono::nanoseconds timestamp; //!< Time of the transmission, or of the failure
    //! SilKit::Services::Can::CanTransmitStatus::Transmitted, or why the error frame was not transmitted
    SilKit::Services::Can::CanTransmitStatus status;
    void* userContext; //!< Optional pointer provided by user when requesting the error frame
};

/*! \brief The checksum fields of a CAN frame transmission, used in CanFrameChecksums::validFields
 */
enum class CanChecksumField : SilKit_Experimental_CanChecksumFields
{
    Crc = SilKit_Experimental_CanChecksumField_Crc,             //!< CanFrameChecksums::crc
    Pcrc = SilKit_Experimental_CanChecksumField_Pcrc,           //!< CanFrameChecksums::pcrc
    Sbc = SilKit_Experimental_CanChecksumField_Sbc,             //!< CanFrameChecksums::sbc
    SbcParity = SilKit_Experimental_CanChecksumField_SbcParity, //!< CanFrameChecksums::sbcParity
    Fcp = SilKit_Experimental_CanChecksumField_Fcp,             //!< CanFrameChecksums::fcp
};

/*! \brief The checksum fields of a CAN frame transmission
 *
 * Only calculated by a network simulator. validFields tells which fields were calculated; a field that is not valid
 * is 0. Without a network simulator, no field is valid. Use IsValid to test a field.
 */
struct CanFrameChecksums
{
    uint32_t crc{0};      //!< CRC field
    uint16_t pcrc{0};     //!< Preface CRC field (XL format only)
    uint8_t sbc{0};       //!< Stuff bit count field, Gray coded (FD and XL format only)
    uint8_t sbcParity{0}; //!< Parity bit of the stuff bit count field (FD and XL format only)
    uint8_t fcp{0};       //!< Format check pattern (XL format only)
    //! The fields above that were calculated, a combination of the CanChecksumField bits
    SilKit_Experimental_CanChecksumFields validFields{0};

    //! True if the given field was calculated
    auto IsValid(CanChecksumField field) const -> bool
    {
        return (validFields & static_cast<SilKit_Experimental_CanChecksumFields>(field)) != 0;
    }
};

/*! \brief A CAN frame event together with the checksum fields of the transmission
 *
 * Cf., \ref AddFrameWithChecksumsHandler
 */
struct CanFrameEventWithChecksums
{
    SilKit::Services::Can::CanFrameEvent frameEvent; //!< The frame event
    CanFrameChecksums checksums;                     //!< The checksum fields of the transmission
};

/*! \brief A change of the transmit error counter (TEC) or the receive error counter (REC) of a CAN controller
 *
 * Only reported by a network simulator. Cf., \ref AddErrorCountersChangeHandler
 */
struct CanErrorCountersChangeEvent
{
    std::chrono::nanoseconds timestamp; //!< Time of the change
    uint32_t transmitErrorCount;        //!< The new transmit error counter (TEC)
    uint32_t receiveErrorCount;         //!< The new receive error counter (REC)
    uint32_t lastTransmitErrorCount;    //!< The transmit error counter (TEC) before the change
    uint32_t lastReceiveErrorCount;     //!< The receive error counter (REC) before the change
};

/*! \brief The current transmit and receive error counters of a CAN controller, cf. \ref GetErrorCounters
 */
struct CanErrorCounters
{
    uint32_t transmitErrorCount{0}; //!< The transmit error counter (TEC)
    uint32_t receiveErrorCount{0};  //!< The receive error counter (REC)
};

/*! \brief Options for a single transmit request
 *
 * Only applied by a network simulator; without one, frames are always transmitted on the first attempt.
 * Cf., \ref SendFrame
 */
struct CanTransmitOptions
{
    //! Maximum number of attempts to transmit the frame; 0 retransmits until the frame is transmitted (the default of
    //! CAN), 1 transmits it once (one-shot mode). A frame that is not transmitted within the attempts is reported as
    //! SilKit::Services::Can::CanTransmitStatus::TransmitFailed.
    uint32_t maxTransmitAttempts{0};
};

/*! \brief Order in which a CAN controller transmits its queued frames
 */
enum class CanTransmitQueueMode : SilKit_Experimental_CanTransmitQueueMode
{
    //! The queued frame with the highest priority (lowest CAN ID) is transmitted first
    PriorityByCanId = SilKit_Experimental_CanTransmitQueueMode_PriorityByCanId,
    /*! The queued frames of this controller are transmitted in the order of their transmit requests; between
     *  controllers, CAN arbitration (lowest CAN ID first) still applies. */
    Fifo = SilKit_Experimental_CanTransmitQueueMode_Fifo,
};

/*! \brief Configuration of the transmit queue of a CAN controller
 *
 * Only applied by a network simulator. Cf., \ref SetTransmitQueueConfiguration
 */
struct CanTransmitQueueConfiguration
{
    CanTransmitQueueMode mode{CanTransmitQueueMode::PriorityByCanId}; //!< Order in which queued frames are transmitted
    //! Maximum number of queued transmit requests; further requests are rejected with
    //! SilKit::Services::Can::CanTransmitStatus::TransmitQueueFull. 0 keeps the network simulator's default.
    uint32_t limit{0};
};

//! Callback type to indicate that the CAN controller saw an error frame. Cf., \ref AddErrorFrameHandler
using CanErrorFrameHandler = SilKit::Services::Can::ICanController::CallbackT<CanErrorFrameEvent>;

//! Callback type to indicate that the error counters of a CAN controller changed. Cf.,
//! \ref AddErrorCountersChangeHandler
using CanErrorCountersChangeHandler = SilKit::Services::Can::ICanController::CallbackT<CanErrorCountersChangeEvent>;

//! Callback type to indicate the result of a request to transmit an error frame. Cf.,
//! \ref AddErrorFrameTransmitHandler
using CanErrorFrameTransmitHandler = SilKit::Services::Can::ICanController::CallbackT<CanErrorFrameTransmitEvent>;

//! Callback type to indicate that a CAN frame was sent or received, with its checksum fields. Cf.,
//! \ref AddFrameWithChecksumsHandler
using CanFrameWithChecksumsHandler = SilKit::Services::Can::ICanController::CallbackT<CanFrameEventWithChecksums>;

} // namespace Can
} // namespace Services
} // namespace Experimental
} // namespace SilKit
