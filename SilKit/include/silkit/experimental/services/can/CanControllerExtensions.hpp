// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include "silkit/experimental/services/can/CanDatatypesExtensions.hpp"
#include "silkit/services/can/ICanController.hpp"

#include "silkit/detail/macros.hpp"


namespace SilKit {
DETAIL_SILKIT_DETAIL_VN_NAMESPACE_BEGIN
namespace Experimental {
namespace Services {
namespace Can {

/*! \brief Add a handler for the error frames that the controller sees on the bus.
 *
 * Error frames on the bus are only reported by a network simulator. Without one, the handler is only called for the
 * error frames that controllers request with \ref SendErrorFrame.
 *
 * \param canController The CAN controller to add the handler.
 * \param handler The callback that is triggered for each error frame.
 *
 * \return Returns a \ref SilKit::Util::HandlerId that can be used to remove the callback.
 */
DETAIL_SILKIT_CPP_API auto AddErrorFrameHandler(SilKit::Services::Can::ICanController* canController,
                                                SilKit::Experimental::Services::Can::CanErrorFrameHandler handler)
    -> SilKit::Util::HandlerId;

/*! \brief Remove an error frame handler by HandlerId on a given controller.
 *
 * \param canController The CAN controller to remove the handler.
 * \param handlerId Identifier of the callback to be removed. Obtained upon adding to respective handler.
 */
DETAIL_SILKIT_CPP_API void RemoveErrorFrameHandler(SilKit::Services::Can::ICanController* canController,
                                                   SilKit::Util::HandlerId handlerId);

/*! \brief Add a handler for changes of the transmit and receive error counters (TEC, REC) of the controller.
 *
 * Error counters are only reported by a network simulator.
 *
 * \param canController The CAN controller to add the handler.
 * \param handler The callback that is triggered when the error counters change.
 *
 * \return Returns a \ref SilKit::Util::HandlerId that can be used to remove the callback.
 */
DETAIL_SILKIT_CPP_API auto AddErrorCountersChangeHandler(
    SilKit::Services::Can::ICanController* canController,
    SilKit::Experimental::Services::Can::CanErrorCountersChangeHandler handler) -> SilKit::Util::HandlerId;

/*! \brief Remove an error counters change handler by HandlerId on a given controller.
 *
 * \param canController The CAN controller to remove the handler.
 * \param handlerId Identifier of the callback to be removed. Obtained upon adding to respective handler.
 */
DETAIL_SILKIT_CPP_API void RemoveErrorCountersChangeHandler(SilKit::Services::Can::ICanController* canController,
                                                            SilKit::Util::HandlerId handlerId);

/*! \brief Request the transmission of a CAN frame with transmit options.
 *
 * Like \ref SilKit::Services::Can::ICanController::SendFrame, but with options for this transmit request. The options
 * are only applied by a network simulator.
 *
 * \param canController The CAN controller that should send the frame.
 * \param frame The CAN frame to transmit.
 * \param transmitOptions The options of this transmit request.
 * \param userContext An optional user provided pointer that is reobtained in the frame transmit handler.
 */
DETAIL_SILKIT_CPP_API void SendFrame(SilKit::Services::Can::ICanController* canController,
                                     const SilKit::Services::Can::CanFrame& frame,
                                     const SilKit::Experimental::Services::Can::CanTransmitOptions& transmitOptions,
                                     void* userContext = nullptr);

/*! \brief Configure the transmit queue of the controller.
 *
 * Only applied by a network simulator. Like the baud rate, the configuration is only sent while a network simulator
 * simulates the controller's network.
 *
 * \param canController The CAN controller whose transmit queue should be configured.
 * \param configuration The transmit queue configuration.
 */
DETAIL_SILKIT_CPP_API void SetTransmitQueueConfiguration(
    SilKit::Services::Can::ICanController* canController,
    const SilKit::Experimental::Services::Can::CanTransmitQueueConfiguration& configuration);

/*! \brief Get the current transmit and receive error counters (TEC, REC) of the controller.
 *
 * The counters are the values of the last change reported to the handlers added with
 * \ref AddErrorCountersChangeHandler. They are 0 until the first change, and always 0 without a network simulator.
 *
 * \param canController The CAN controller whose error counters should be returned.
 *
 * \return The error counters of the controller.
 */
DETAIL_SILKIT_CPP_API auto GetErrorCounters(SilKit::Services::Can::ICanController* canController)
    -> SilKit::Experimental::Services::Can::CanErrorCounters;

/*! \brief Request the transmission of an error frame, like CAPL's output(errorFrame).
 *
 * A network simulator reports the error frame to the other controllers and the result to the handlers added with
 * \ref AddErrorFrameTransmitHandler. Without a network simulator, the controller must be started; the error frame is
 * then delivered as requested to the error frame handlers of all controllers (as TX to the sender, as RX to the
 * others), and reported as CanTransmitStatus::Transmitted. It takes no bus time and does not change error counters.
 *
 * \param canController The CAN controller that should send the error frame.
 * \param errorFrame The error frame to transmit.
 * \param userContext An optional user provided pointer that is reobtained in the error frame transmit handler.
 */
DETAIL_SILKIT_CPP_API void SendErrorFrame(
    SilKit::Services::Can::ICanController* canController,
    const SilKit::Experimental::Services::Can::CanErrorFrameRequest& errorFrame = {}, void* userContext = nullptr);

/*! \brief Add a handler for the results of the controller's error frame requests.
 *
 * \param canController The CAN controller to add the handler.
 * \param handler The callback that is triggered when a requested error frame was transmitted or failed.
 *
 * \return Returns a \ref SilKit::Util::HandlerId that can be used to remove the callback.
 */
DETAIL_SILKIT_CPP_API auto AddErrorFrameTransmitHandler(
    SilKit::Services::Can::ICanController* canController,
    SilKit::Experimental::Services::Can::CanErrorFrameTransmitHandler handler) -> SilKit::Util::HandlerId;

/*! \brief Remove an error frame transmit handler by HandlerId on a given controller.
 *
 * \param canController The CAN controller to remove the handler.
 * \param handlerId Identifier of the callback to be removed. Obtained upon adding to respective handler.
 */
DETAIL_SILKIT_CPP_API void RemoveErrorFrameTransmitHandler(SilKit::Services::Can::ICanController* canController,
                                                           SilKit::Util::HandlerId handlerId);

/*! \brief Add a handler for CAN frames together with the checksum fields of their transmission.
 *
 * Like \ref SilKit::Services::Can::ICanController::AddFrameHandler; the checksum fields are only calculated by a
 * network simulator, and CanFrameChecksums::validFields tells which of them are set.
 *
 * \param canController The CAN controller to add the handler.
 * \param handler The callback that is triggered when a frame is sent or received.
 * \param directionMask A bit mask defining the transmit direction of the frames (rx/tx).
 *
 * \return Returns a \ref SilKit::Util::HandlerId that can be used to remove the callback.
 */
DETAIL_SILKIT_CPP_API auto AddFrameWithChecksumsHandler(
    SilKit::Services::Can::ICanController* canController,
    SilKit::Experimental::Services::Can::CanFrameWithChecksumsHandler handler,
    SilKit::Services::DirectionMask directionMask = (SilKit::Services::DirectionMask)
        SilKit::Services::TransmitDirection::RX) -> SilKit::Util::HandlerId;

/*! \brief Remove a frame with checksums handler by HandlerId on a given controller.
 *
 * \param canController The CAN controller to remove the handler.
 * \param handlerId Identifier of the callback to be removed. Obtained upon adding to respective handler.
 */
DETAIL_SILKIT_CPP_API void RemoveFrameWithChecksumsHandler(SilKit::Services::Can::ICanController* canController,
                                                           SilKit::Util::HandlerId handlerId);

} // namespace Can
} // namespace Services
} // namespace Experimental
DETAIL_SILKIT_DETAIL_VN_NAMESPACE_CLOSE
} // namespace SilKit


//! \cond DOCUMENT_HEADER_ONLY_DETAILS
#include "silkit/detail/impl/experimental/services/can/CanControllerExtensions.ipp"
//! \endcond
