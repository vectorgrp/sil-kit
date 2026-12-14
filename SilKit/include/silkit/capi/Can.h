// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once
#include <stdint.h>
#include "silkit/capi/SilKitMacros.h"
#include "silkit/capi/Types.h"
#include "silkit/capi/InterfaceIdentifiers.h"

#pragma pack(push)
#pragma pack(8)

SILKIT_BEGIN_DECLS

/*! The available flags within the flags member of a CAN frame.
*/
typedef uint32_t SilKit_CanFrameFlag;
#define SilKit_CanFrameFlag_ide ((SilKit_CanFrameFlag)BIT(9))  //!< Identifier Extension
#define SilKit_CanFrameFlag_rtr ((SilKit_CanFrameFlag)BIT(4))  //!< Remote Transmission Request
#define SilKit_CanFrameFlag_fdf ((SilKit_CanFrameFlag)BIT(12)) //!< FD Format Indicator
#define SilKit_CanFrameFlag_brs ((SilKit_CanFrameFlag)BIT(13)) //!< Bit Rate Switch  (for FD Format only)
#define SilKit_CanFrameFlag_esi ((SilKit_CanFrameFlag)BIT(14)) //!< Error State indicator (for FD Format only)
#define SilKit_CanFrameFlag_xlf ((SilKit_CanFrameFlag)BIT(15)) //!< XL Format Indicator
#define SilKit_CanFrameFlag_sec ((SilKit_CanFrameFlag)BIT(16)) //!< Simple Extended Content (for XL Format only)

/*! \brief A CAN frame
    */
struct SilKit_CanFrame
{
    SilKit_StructHeader structHeader; //!< The interface id specifying which version of this struct was obtained
    uint32_t id;                      //!< CAN Identifier
    SilKit_CanFrameFlag flags;        //!< CAN Arbitration and Control Field Flags; see SilKit_CanFrameFlag
    uint16_t dlc;                     //!< Data Length Code - determined by a network simulator if available
    uint8_t sdt;  //!< SDU type - describes the structure of the frames Data Field content (for XL Format only)
    uint8_t vcid; //!< Virtual CAN network ID (for XL Format only)
    uint32_t af;  //!< Acceptance field (for XL Format only)

    SilKit_ByteVector data; //!< Data field containing the payload
};
typedef struct SilKit_CanFrame SilKit_CanFrame;

struct SilKit_CanFrameEvent
{
    SilKit_StructHeader structHeader; //!< The interface id specifying which version of this struct was obtained
    SilKit_NanosecondsTime timestamp; //!< Reception time
    SilKit_CanFrame* frame;           //!< The CAN Frame that corresponds to the meta data
    SilKit_Direction direction;       //!< The transmit direction of the CAN frame (TX/RX)
    void* userContext;                //!< Optional pointer provided by user when sending the frame
};
typedef struct SilKit_CanFrameEvent SilKit_CanFrameEvent;


typedef int32_t SilKit_CanTransmitStatus;

/*! The message was successfully transmitted on the CAN bus.
*/
#define SilKit_CanTransmitStatus_Transmitted ((SilKit_CanTransmitStatus)BIT(0))

/*! The transmit request was removed from the transmit queue before it was transmitted, e.g., because the transmit
* requests were canceled or the controller was reset or went bus off.
*
* Only reported by a network simulator; without one, frames are always transmitted.
*/
#define SilKit_CanTransmitStatus_Canceled ((SilKit_CanTransmitStatus)BIT(1))

/*! The transmit request was rejected, because the transmit queue is full.
*/
#define SilKit_CanTransmitStatus_TransmitQueueFull ((SilKit_CanTransmitStatus)BIT(2))

/* (SilKit_CanTransmitStatus) BIT(3) is RESERVED (used to be SilKit_CanTransmitStatus_DuplicatedTransmitId) */

/*! The frame was not transmitted within the maximum number of transmit attempts, see
* \ref SilKit_Experimental_CanTransmitOptions.
*
* Only reported by a network simulator.
*/
#define SilKit_CanTransmitStatus_TransmitFailed ((SilKit_CanTransmitStatus)BIT(4))

/*! The transmit request was rejected, because the frame is invalid, e.g., its flags or data length don't match.
*
* Only reported by a network simulator.
*/
#define SilKit_CanTransmitStatus_InvalidFrame ((SilKit_CanTransmitStatus)BIT(5))

/*! Combines all available transmit statuses.
 */
#define SilKit_CanTransmitStatus_DefaultMask \
    (SilKit_CanTransmitStatus_Transmitted | SilKit_CanTransmitStatus_Canceled \
     | SilKit_CanTransmitStatus_TransmitQueueFull | SilKit_CanTransmitStatus_TransmitFailed \
     | SilKit_CanTransmitStatus_InvalidFrame)

/*! \brief The acknowledgment of a CAN message, sent to the controller
*/
struct SilKit_CanFrameTransmitEvent
{
    SilKit_StructHeader structHeader; //!< The interface id specifying which version of this struct was obtained
    void* userContext; //!< Value that was provided by user in corresponding parameter on send of CAN frame
    SilKit_NanosecondsTime timestamp; //!< Reception time
    SilKit_CanTransmitStatus status;  //!< Status of the CanTransmitRequest
    /*! Identifies the CAN id to which this CanFrameTransmitEvent refers to.
     *
     * \version Check: SK_ID_GET_VERSION(SilKit_Struct_GetId(event)) >= 2
     *
     * You must check that the structure version is sufficient before accessing this field.
     * Added in SIL Kit version 4.0.11.
     */
    uint32_t canId;
};
typedef struct SilKit_CanFrameTransmitEvent SilKit_CanFrameTransmitEvent;

/*! \brief CAN Controller state according to AUTOSAR specification AUTOSAR_SWS_CANDriver 4.3.1
*/
typedef int32_t SilKit_CanControllerState;
/*! CAN controller is not initialized (initial state after reset).
*/
#define SilKit_CanControllerState_Uninit ((SilKit_CanControllerState)0)
/*! CAN controller is initialized but does not participate on the CAN bus.
*/
#define SilKit_CanControllerState_Stopped ((SilKit_CanControllerState)1)
/*! CAN controller is in normal operation mode.
*/
#define SilKit_CanControllerState_Started ((SilKit_CanControllerState)2)
/*! CAN controller is in sleep mode which is similar to the Stopped state.
*/
#define SilKit_CanControllerState_Sleep ((SilKit_CanControllerState)3)

/*! \brief An incoming state change of a CAN controller
*/
struct SilKit_CanStateChangeEvent
{
    SilKit_StructHeader structHeader; //!< The interface id specifying which version of this struct was obtained
    SilKit_NanosecondsTime timestamp; //!< Reception time
    SilKit_CanControllerState state;  //!< CAN controller state
};
typedef struct SilKit_CanStateChangeEvent SilKit_CanStateChangeEvent;

/*! \brief Error state of a CAN node according to CAN specification.
*/
typedef int32_t SilKit_CanErrorState;
/*! Error State is Not Available, because CAN controller is in state Uninit.
*
* *AUTOSAR Doc:* Successful transmission.
*/
#define SilKit_CanErrorState_NotAvailable ((SilKit_CanControllerState)0)
/*! Error Active Mode, the CAN controller is allowed to send messages and active error flags.
*/
#define SilKit_CanErrorState_ErrorActive ((SilKit_CanControllerState)1)
/*! Error Passive Mode, the CAN controller is still allowed to send messages, but must not send active error flags.
*/
#define SilKit_CanErrorState_ErrorPassive ((SilKit_CanControllerState)2)
/*! Only reported by a network simulator.
*
* *AUTOSAR Doc:* Bus Off Mode, the CAN controller does not take part in communication.
*/
#define SilKit_CanErrorState_BusOff ((SilKit_CanControllerState)3)

/*! \brief An incoming state change of a CAN controller
*/
struct SilKit_CanErrorStateChangeEvent
{
    SilKit_StructHeader structHeader; //!< The interface id specifying which version of this struct was obtained
    SilKit_NanosecondsTime timestamp; //!< Reception time
    SilKit_CanErrorState errorState;  //!< CAN controller error state
};
typedef struct SilKit_CanErrorStateChangeEvent SilKit_CanErrorStateChangeEvent;

typedef struct SilKit_CanController SilKit_CanController;

/*! Callback type to indicate that a CanTransmitAcknowledge has been received.
* \param context The by the user provided context on registration.
* \param controller The CAN controller that received the acknowledge.
* \param frameTransmitEvent The incoming CAN frame transmit event.
*/
typedef void(SilKitFPTR* SilKit_CanFrameTransmitHandler_t)(void* context, SilKit_CanController* controller,
                                                           SilKit_CanFrameTransmitEvent* frameTransmitEvent);

/*! Callback type to indicate that a CanMessage has been received.
* \param context The by the user provided context on registration.
* \param controller The CAN controller that received the message.
* \param frameEvent The incoming CAN frame event containing timestamp, transmit ID and referencing the CAN frame itself.
*/
typedef void(SilKitFPTR* SilKit_CanFrameHandler_t)(void* context, SilKit_CanController* controller,
                                                   SilKit_CanFrameEvent* frameEvent);

/*! Callback type to indicate that the State of the CAN Controller has changed.
* \param context The by the user provided context on registration.
* \param controller The CAN controller that changed its state.
* \param stateChangeEvent The state change event containing timestamp and new state.
*/
typedef void(SilKitFPTR* SilKit_CanStateChangeHandler_t)(void* context, SilKit_CanController* controller,
                                                         SilKit_CanStateChangeEvent* stateChangeEvent);

/*! Callback type to indicate that the controller CAN error state has changed.
* \param context The by the user provided context on registration.
* \param controller The CAN controller that received the message.
* \param errorStateChangeEvent The error state change event containing timestamp and new error state.
*/
typedef void(SilKitFPTR* SilKit_CanErrorStateChangeHandler_t)(void* context, SilKit_CanController* controller,
                                                              SilKit_CanErrorStateChangeEvent* errorStateChangeEvent);

/*! \brief Create a CAN controller at this SIL Kit simulation participant.
 * \param outCanController Pointer that refers to the resulting CAN controller (out parameter).
 * \param participant The simulation participant at which the CAN controller should be created.
 * \param name The name of the new CAN controller (UTF-8).
 * \param network The network of the CAN controller to operate in (UTF-8).
 *
 * The lifetime of the resulting CAN controller is directly bound to the lifetime of the simulation participant.
 * There is no further cleanup necessary except for destroying the simulation participant at the end of the 
 * simulation.
 * The object returned must not be deallocated using free()!
 */
SilKitAPI SilKit_ReturnCode SilKitCALL SilKit_CanController_Create(SilKit_CanController** outCanController,
                                                                   SilKit_Participant* participant, const char* name,
                                                                   const char* network);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_CanController_Create_t)(SilKit_CanController** outCanController,
                                                                     SilKit_Participant* participant, const char* name,
                                                                     const char* network);

/*! \brief Start the CAN controller
*
* \ref SilKit_CanController_Reset(), \ref SilKit_CanController_Stop(), \ref SilKit_CanController_Sleep()
*/
SilKitAPI SilKit_ReturnCode SilKitCALL SilKit_CanController_Start(SilKit_CanController* controller);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_CanController_Start_t)(SilKit_CanController* controller);

/*! \brief Stop the CAN controller
*
* \ref SilKit_CanController_Reset(), \ref SilKit_CanController_Start(), \ref SilKit_CanController_Sleep()
*/
SilKitAPI SilKit_ReturnCode SilKitCALL SilKit_CanController_Stop(SilKit_CanController* controller);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_CanController_Stop_t)(SilKit_CanController* controller);

/*! \brief Reset the CAN controller
*
* Resets the controller's Transmit Error Count (TEC) and the
* Receive Error Count (REC). Furthermore, sets the
* CAN controller state to CanControllerState::Uninit and the
* controller's error state to CanErrorState::NotAvailable.
*
* \ref SilKit_CanController_Start(), \ref SilKit_CanController_Stop(), \ref SilKit_CanController_Sleep()
*/
SilKitAPI SilKit_ReturnCode SilKitCALL SilKit_CanController_Reset(SilKit_CanController* controller);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_CanController_Reset_t)(SilKit_CanController* controller);

/*! \brief Put the CAN controller in sleep mode
*
* \ref SilKit_CanController_Reset(), SilKit_CanController_Start(), \ref SilKit_CanController_Stop()
*/
SilKitAPI SilKit_ReturnCode SilKitCALL SilKit_CanController_Sleep(SilKit_CanController* controller);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_CanController_Sleep_t)(SilKit_CanController* controller);

/*! \brief Request the transmission of a CanFrame
*
* The CanFrame must provide a valid CAN
* ID and valid flags. The controller
* must be in the Started state to transmit and receive messages.
*
* \param controller The CAN controller that should send the CAN frame.
* \param frame The CAN frame to transmit.
* \param userContext A user provided context pointer, that is
* reobtained in the SilKit_CanController_AddFrameTransmitHandler
* handler.
*/
SilKitAPI SilKit_ReturnCode SilKitCALL SilKit_CanController_SendFrame(SilKit_CanController* controller,
                                                                      SilKit_CanFrame* frame, void* userContext);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_CanController_SendFrame_t)(SilKit_CanController* controller,
                                                                        SilKit_CanFrame* frame, void* userContext);

/*! \brief Configure the baud rate of the controller
 *
 * \param controller The CAN controller for which the baud rate should be changed.
 *
 * \param rate Baud rate for regular (non FD) CAN messages given
 * in bps; valid range: 0 to 2'000'000
 *
 * \param fdRate Baud rate for CAN FD messages given in bps; valid
 * range: 0 to 16'000'000
 *
 * \param xlRate Baud rate for CAN XL messages given in bps; valid
 * range: 0 to 20'000'000
 *
 * In a detailed simulation, the baud rate is used to calculate
 * transmission delays of CAN messages and to determine proper
 * configuration and interoperation of the connected controllers.
 */
SilKitAPI SilKit_ReturnCode SilKitCALL SilKit_CanController_SetBaudRate(SilKit_CanController* controller, uint32_t rate,
                                                                        uint32_t fdRate, uint32_t xlRate);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_CanController_SetBaudRate_t)(SilKit_CanController* controller,
                                                                          uint32_t rate, uint32_t fdRate,
                                                                          uint32_t xlRate);

/*! \brief Register a callback for the TX status of sent CAN messages
*
* The registered handler is called when a CAN message was
* successfully transmitted on the bus or when an error occurred.
*
* NB: Full support in a detailed simulation. In simple simulation, all
* messages are automatically positively acknowledged.
*
* \param controller The CAN controller for which the callback should be registered.
* \param context The user provided context pointer, that is reobtained in the callback.
* \param handler The handler to be called on transmit acknowledge.
* \param statusMask A mask to select for which transmit statuses the handler should be called.
* \param outHandlerId The handler identifier that can be used to remove the callback.
*/
SilKitAPI SilKit_ReturnCode SilKitCALL SilKit_CanController_AddFrameTransmitHandler(
    SilKit_CanController* controller, void* context, SilKit_CanFrameTransmitHandler_t handler,
    SilKit_CanTransmitStatus statusMask, SilKit_HandlerId* outHandlerId);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_CanController_AddFrameTransmitHandler_t)(
    SilKit_CanController* controller, void* context, SilKit_CanFrameTransmitHandler_t handler,
    SilKit_CanTransmitStatus statusMask, SilKit_HandlerId* outHandlerId);

/*! \brief  Remove a \ref SilKit_CanFrameTransmitHandler_t by SilKit_HandlerId on this controller 
*
* \param controller The CAN controller for which the callback should be removed.
* \param handlerId Identifier of the callback to be removed. Obtained upon adding to respective handler.
*/
SilKitAPI SilKit_ReturnCode SilKitCALL SilKit_CanController_RemoveFrameTransmitHandler(SilKit_CanController* controller,
                                                                                       SilKit_HandlerId handlerId);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_CanController_RemoveFrameTransmitHandler_t)(
    SilKit_CanController* controller, SilKit_HandlerId handlerId);

/*! \brief Register a callback for CAN message reception
*
* The registered handler is called when the controller receives a
* new CAN frame.
*
* \param controller The CAN controller for which the message callback should be registered.
* \param context The user provided context pointer, that is reobtained in the callback.
* \param handler The handler to be called on reception.
* \param directionMask A bit mask defining the transmit direction of the messages (rx/tx)
* \param outHandlerId The handler identifier that can be used to remove the callback.
*/
SilKitAPI SilKit_ReturnCode SilKitCALL SilKit_CanController_AddFrameHandler(SilKit_CanController* controller,
                                                                            void* context,
                                                                            SilKit_CanFrameHandler_t handler,
                                                                            SilKit_Direction directionMask,
                                                                            SilKit_HandlerId* outHandlerId);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_CanController_AddFrameHandler_t)(SilKit_CanController* controller,
                                                                              void* context,
                                                                              SilKit_CanFrameHandler_t handler,
                                                                              SilKit_Direction directionMask,
                                                                              SilKit_HandlerId* outHandlerId);

/*! \brief  Remove a \ref SilKit_CanFrameHandler_t by SilKit_HandlerId on this controller 
*
* \param controller The CAN controller for which the callback should be removed.
* \param handlerId Identifier of the callback to be removed. Obtained upon adding to respective handler.
*/
SilKitAPI SilKit_ReturnCode SilKitCALL SilKit_CanController_RemoveFrameHandler(SilKit_CanController* controller,
                                                                               SilKit_HandlerId handlerId);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_CanController_RemoveFrameHandler_t)(SilKit_CanController* controller,
                                                                                 SilKit_HandlerId handlerId);

/*! \brief Register a callback for controller state changes
*
* The registered handler is called when the CanControllerState of
* the controller changes. E.g., after starting the controller, the
* state changes from SilKit_CanControllerState_Uninit to
* SilKit_CanControllerState_Started.
*
* \param controller The CAN controller for which the state change callback should be registered.
* \param context The user provided context pointer, that is reobtained in the callback.
* \param handler The handler to be called on state change.
* \param outHandlerId The handler identifier that can be used to remove the callback.
*/
SilKitAPI SilKit_ReturnCode SilKitCALL
SilKit_CanController_AddStateChangeHandler(SilKit_CanController* controller, void* context,
                                           SilKit_CanStateChangeHandler_t handler, SilKit_HandlerId* outHandlerId);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_CanController_AddStateChangeHandler_t)(
    SilKit_CanController* controller, void* context, SilKit_CanStateChangeHandler_t handler,
    SilKit_HandlerId* outHandlerId);

/*! \brief  Remove a \ref SilKit_CanStateChangeHandler_t by SilKit_HandlerId on this controller 
*
* \param controller The CAN controller for which the callback should be removed.
* \param handlerId Identifier of the callback to be removed. Obtained upon adding to respective handler.
*/
SilKitAPI SilKit_ReturnCode SilKitCALL SilKit_CanController_RemoveStateChangeHandler(SilKit_CanController* controller,
                                                                                     SilKit_HandlerId handlerId);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_CanController_RemoveStateChangeHandler_t)(SilKit_CanController* controller,
                                                                                       SilKit_HandlerId handlerId);

/*! \brief Register a callback for changes of the controller's error state
*
* The registered handler is called when the CanErrorState of the
* controller changes. During normal operation, the controller
* should be in state SilKit_CanErrorState_ErrorActive. The states correspond
* to the error state handling protocol of the CAN specification.
*
* \param controller The CAN controller for which the error state callback should be registered.
* \param context The user provided context pointer, that is reobtained in the callback.
* \param handler The handler to be called on error state change.
* \param outHandlerId The handler identifier that can be used to remove the callback.
*/
SilKitAPI SilKit_ReturnCode SilKitCALL SilKit_CanController_AddErrorStateChangeHandler(
    SilKit_CanController* controller, void* context, SilKit_CanErrorStateChangeHandler_t handler,
    SilKit_HandlerId* outHandlerId);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_CanController_AddErrorStateChangeHandler_t)(
    SilKit_CanController* controller, void* context, SilKit_CanErrorStateChangeHandler_t handler,
    SilKit_HandlerId* outHandlerId);

/*! \brief  Remove a \ref SilKit_CanErrorStateChangeHandler_t by SilKit_HandlerId on this controller 
*
* \param controller The CAN controller for which the callback should be removed.
* \param handlerId Identifier of the callback to be removed. Obtained upon adding to respective handler.
*/
SilKitAPI SilKit_ReturnCode SilKitCALL
SilKit_CanController_RemoveErrorStateChangeHandler(SilKit_CanController* controller, SilKit_HandlerId handlerId);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_CanController_RemoveErrorStateChangeHandler_t)(
    SilKit_CanController* controller, SilKit_HandlerId handlerId);

// --------------------------------
// Experimental: error frames, error counters and transmit options (reported and applied by a network simulator)
// --------------------------------

/*! \brief Kind of a CAN error, according to ISO 11898-1
*/
typedef int32_t SilKit_Experimental_CanErrorType;
/*! The error is not specified. */
#define SilKit_Experimental_CanErrorType_Undefined ((SilKit_Experimental_CanErrorType)0)
/*! A node transmits a bit but sees a different level on the bus. */
#define SilKit_Experimental_CanErrorType_BitError ((SilKit_Experimental_CanErrorType)1)
/*! More than five consecutive bits of the same level (violates the bit stuffing rule). */
#define SilKit_Experimental_CanErrorType_StuffError ((SilKit_Experimental_CanErrorType)2)
/*! A receiver calculates a CRC that does not match the CRC of the frame. */
#define SilKit_Experimental_CanErrorType_CrcError ((SilKit_Experimental_CanErrorType)3)
/*! A fixed-form bit field contains an illegal bit (e.g., a delimiter). */
#define SilKit_Experimental_CanErrorType_FormError ((SilKit_Experimental_CanErrorType)4)
/*! The transmitter does not see a dominant bit in the ACK slot. */
#define SilKit_Experimental_CanErrorType_AckError ((SilKit_Experimental_CanErrorType)5)

/*! \brief The side of a frame transmission that sent an error flag
*/
typedef int32_t SilKit_Experimental_CanErrorSide;
/*! The side is not specified. */
#define SilKit_Experimental_CanErrorSide_Undefined ((SilKit_Experimental_CanErrorSide)0)
/*! The transmitter of the affected frame sent the error flag. */
#define SilKit_Experimental_CanErrorSide_Tx ((SilKit_Experimental_CanErrorSide)1)
/*! A receiver of the affected frame sent the error flag. */
#define SilKit_Experimental_CanErrorSide_Rx ((SilKit_Experimental_CanErrorSide)2)

/*! \brief An error frame on the CAN bus, seen by a CAN controller
*
* Only reported by a network simulator.
*/
struct SilKit_Experimental_CanErrorFrameEvent
{
    SilKit_StructHeader structHeader; //!< The interface id specifying which version of this struct was obtained
    SilKit_NanosecondsTime timestamp; //!< Time of the error frame
    //! The error that caused the error frame
    SilKit_Experimental_CanErrorType errorType;
    /*! SilKit_Direction_Send if this controller transmitted the error flag, SilKit_Direction_Receive if another
     *  controller did. */
    SilKit_Direction direction;
    //! Position of the erroneous bit, counted from the start of frame, including stuff bits
    uint16_t errorBitPosition;
    uint16_t errorBitsDominant;  //!< Number of dominant bits of the error flag
    uint16_t errorBitsRecessive; //!< Number of recessive bits of the error delimiter
    //! Whether the transmitter or a receiver of the affected frame sent the error flag
    SilKit_Experimental_CanErrorSide errorSide;
    /*! The frame the error occurred on; never null. All fields are 0 and the data is empty if the error is not tied
     *  to a frame. */
    SilKit_CanFrame* affectedFrame;
};
typedef struct SilKit_Experimental_CanErrorFrameEvent SilKit_Experimental_CanErrorFrameEvent;

/*! \brief A request to transmit an error frame
*
* Only applied by a network simulator, which reports the error frame to the other controllers with these values.
*/
struct SilKit_Experimental_CanErrorFrameRequest
{
    SilKit_StructHeader structHeader; //!< The interface id specifying which version of this struct was obtained
    SilKit_Experimental_CanErrorType errorType; //!< The error to report
    SilKit_Experimental_CanErrorSide errorSide; //!< The side to report
    //! Position of the erroneous bit to report, counted from the start of frame, including stuff bits
    uint16_t errorBitPosition;
    uint16_t errorBitsDominant;  //!< Number of dominant bits of the error flag
    uint16_t errorBitsRecessive; //!< Number of recessive bits of the error delimiter
};
typedef struct SilKit_Experimental_CanErrorFrameRequest SilKit_Experimental_CanErrorFrameRequest;

/*! \brief The result of a request to transmit an error frame
*
* Only reported by a network simulator.
*/
struct SilKit_Experimental_CanErrorFrameTransmitEvent
{
    SilKit_StructHeader structHeader; //!< The interface id specifying which version of this struct was obtained
    SilKit_NanosecondsTime timestamp; //!< Time of the transmission, or of the failure
    //! SilKit_CanTransmitStatus_Transmitted, or why the error frame was not transmitted
    SilKit_CanTransmitStatus status;
    void* userContext; //!< Optional pointer provided by user when requesting the error frame
};
typedef struct SilKit_Experimental_CanErrorFrameTransmitEvent SilKit_Experimental_CanErrorFrameTransmitEvent;

/*! \brief Bit mask of the checksum fields of a CAN frame transmission, cf. SilKit_Experimental_CanFrameEventWithChecksums
*/
typedef uint8_t SilKit_Experimental_CanChecksumFields;

#define SilKit_Experimental_CanChecksumField_Crc ((SilKit_Experimental_CanChecksumFields)0x01)       //!< crc
#define SilKit_Experimental_CanChecksumField_Pcrc ((SilKit_Experimental_CanChecksumFields)0x02)      //!< pcrc
#define SilKit_Experimental_CanChecksumField_Sbc ((SilKit_Experimental_CanChecksumFields)0x04)       //!< sbc
#define SilKit_Experimental_CanChecksumField_SbcParity ((SilKit_Experimental_CanChecksumFields)0x08) //!< sbcParity
#define SilKit_Experimental_CanChecksumField_Fcp ((SilKit_Experimental_CanChecksumFields)0x10)       //!< fcp

/*! \brief A CAN frame event together with the checksum fields of the transmission
*
* The checksum fields are only calculated by a network simulator. validFields tells which of them are set: a field
* that is not in validFields was not calculated and is 0. Without a network simulator, validFields is 0. A network
* simulator also produces frame events with this struct, cf. SilKit_Experimental_CanEventProducer_Produce.
*/
struct SilKit_Experimental_CanFrameEventWithChecksums
{
    SilKit_StructHeader structHeader; //!< The interface id specifying which version of this struct was obtained
    SilKit_CanFrameEvent* frameEvent; //!< The frame event
    uint32_t crc;                     //!< CRC field
    uint16_t pcrc;                    //!< Preface CRC field (XL format only)
    uint8_t sbc;                      //!< Stuff bit count field, Gray coded (FD and XL format only)
    uint8_t sbcParity;                //!< Parity bit of the stuff bit count field (FD and XL format only)
    uint8_t fcp;                      //!< Format check pattern (XL format only)
    //! The fields above that were calculated, a combination of SilKit_Experimental_CanChecksumField_*
    SilKit_Experimental_CanChecksumFields validFields;
};
typedef struct SilKit_Experimental_CanFrameEventWithChecksums SilKit_Experimental_CanFrameEventWithChecksums;

/*! \brief A change of the transmit error counter (TEC) or the receive error counter (REC) of a CAN controller
*
* Only reported by a network simulator.
*/
struct SilKit_Experimental_CanErrorCountersChangeEvent
{
    SilKit_StructHeader structHeader; //!< The interface id specifying which version of this struct was obtained
    SilKit_NanosecondsTime timestamp; //!< Time of the change
    uint32_t transmitErrorCount;      //!< The new transmit error counter (TEC)
    uint32_t receiveErrorCount;       //!< The new receive error counter (REC)
    uint32_t lastTransmitErrorCount;  //!< The transmit error counter (TEC) before the change
    uint32_t lastReceiveErrorCount;   //!< The receive error counter (REC) before the change
};
typedef struct SilKit_Experimental_CanErrorCountersChangeEvent SilKit_Experimental_CanErrorCountersChangeEvent;

/*! \brief Options for a single transmit request
*
* Only applied by a network simulator; without one, frames are always transmitted on the first attempt.
*/
struct SilKit_Experimental_CanTransmitOptions
{
    SilKit_StructHeader structHeader; //!< The interface id specifying which version of this struct was obtained
    /*! Maximum number of attempts to transmit the frame; 0 retransmits until the frame is transmitted (the default of
     *  CAN), 1 transmits it once (one-shot mode). A frame that is not transmitted within the attempts is reported as
     *  SilKit_CanTransmitStatus_TransmitFailed. */
    uint32_t maxTransmitAttempts;
};
typedef struct SilKit_Experimental_CanTransmitOptions SilKit_Experimental_CanTransmitOptions;

/*! \brief Order in which a CAN controller transmits its queued frames
*/
typedef int32_t SilKit_Experimental_CanTransmitQueueMode;
/*! The queued frame with the highest priority (lowest CAN ID) is transmitted first. */
#define SilKit_Experimental_CanTransmitQueueMode_PriorityByCanId ((SilKit_Experimental_CanTransmitQueueMode)0)
/*! The queued frames of this controller are transmitted in the order of their transmit requests; between
 *  controllers, CAN arbitration (lowest CAN ID first) still applies. */
#define SilKit_Experimental_CanTransmitQueueMode_Fifo ((SilKit_Experimental_CanTransmitQueueMode)1)

/*! \brief Configuration of the transmit queue of a CAN controller
*
* Only applied by a network simulator.
*/
struct SilKit_Experimental_CanTransmitQueueConfiguration
{
    SilKit_StructHeader structHeader; //!< The interface id specifying which version of this struct was obtained
    //! Order in which queued frames are transmitted
    SilKit_Experimental_CanTransmitQueueMode mode;
    /*! Maximum number of queued transmit requests; further requests are rejected with
     *  SilKit_CanTransmitStatus_TransmitQueueFull. 0 keeps the network simulator's default. */
    uint32_t limit;
};
typedef struct SilKit_Experimental_CanTransmitQueueConfiguration SilKit_Experimental_CanTransmitQueueConfiguration;

/*! Callback type to indicate that the CAN controller saw an error frame.
* \param context The by the user provided context on registration.
* \param controller The CAN controller that saw the error frame.
* \param errorFrameEvent The error frame event.
*/
typedef void(SilKitFPTR* SilKit_Experimental_CanErrorFrameHandler_t)(
    void* context, SilKit_CanController* controller, SilKit_Experimental_CanErrorFrameEvent* errorFrameEvent);

/*! Callback type to indicate that the error counters of the CAN controller changed.
* \param context The by the user provided context on registration.
* \param controller The CAN controller whose error counters changed.
* \param errorCountersChangeEvent The event containing the new error counters.
*/
typedef void(SilKitFPTR* SilKit_Experimental_CanErrorCountersChangeHandler_t)(
    void* context, SilKit_CanController* controller,
    SilKit_Experimental_CanErrorCountersChangeEvent* errorCountersChangeEvent);

/*! Callback type to indicate the result of a request to transmit an error frame.
* \param context The by the user provided context on registration.
* \param controller The CAN controller that requested the error frame.
* \param errorFrameTransmitEvent The event containing the transmit status.
*/
typedef void(SilKitFPTR* SilKit_Experimental_CanErrorFrameTransmitHandler_t)(
    void* context, SilKit_CanController* controller,
    SilKit_Experimental_CanErrorFrameTransmitEvent* errorFrameTransmitEvent);

/*! Callback type to indicate that a CAN frame has been sent or received, together with its checksum fields.
* \param context The by the user provided context on registration.
* \param controller The CAN controller that sent or received the frame.
* \param frameEvent The frame event with the checksum fields.
*/
typedef void(SilKitFPTR* SilKit_Experimental_CanFrameWithChecksumsHandler_t)(
    void* context, SilKit_CanController* controller, SilKit_Experimental_CanFrameEventWithChecksums* frameEvent);

/*! \brief Register a callback for error frames seen by the controller
*
* Error frames on the bus are only reported by a network simulator. Without one, the handler is only called for the
* error frames that controllers request with SilKit_Experimental_CanController_SendErrorFrame.
*
* \param controller The CAN controller for which the callback should be registered.
* \param context The user provided context pointer, that is reobtained in the callback.
* \param handler The handler to be called on an error frame.
* \param outHandlerId The handler identifier that can be used to remove the callback.
*/
SilKitAPI SilKit_ReturnCode SilKitCALL SilKit_Experimental_CanController_AddErrorFrameHandler(
    SilKit_CanController* controller, void* context, SilKit_Experimental_CanErrorFrameHandler_t handler,
    SilKit_HandlerId* outHandlerId);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_Experimental_CanController_AddErrorFrameHandler_t)(
    SilKit_CanController* controller, void* context, SilKit_Experimental_CanErrorFrameHandler_t handler,
    SilKit_HandlerId* outHandlerId);

/*! \brief Remove a \ref SilKit_Experimental_CanErrorFrameHandler_t by SilKit_HandlerId on this controller
*
* \param controller The CAN controller for which the callback should be removed.
* \param handlerId Identifier of the callback to be removed. Obtained upon adding to respective handler.
*/
SilKitAPI SilKit_ReturnCode SilKitCALL
SilKit_Experimental_CanController_RemoveErrorFrameHandler(SilKit_CanController* controller, SilKit_HandlerId handlerId);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_Experimental_CanController_RemoveErrorFrameHandler_t)(
    SilKit_CanController* controller, SilKit_HandlerId handlerId);

/*! \brief Register a callback for changes of the controller's error counters
*
* Error counters are only reported by a network simulator.
*
* \param controller The CAN controller for which the callback should be registered.
* \param context The user provided context pointer, that is reobtained in the callback.
* \param handler The handler to be called when the error counters change.
* \param outHandlerId The handler identifier that can be used to remove the callback.
*/
SilKitAPI SilKit_ReturnCode SilKitCALL SilKit_Experimental_CanController_AddErrorCountersChangeHandler(
    SilKit_CanController* controller, void* context, SilKit_Experimental_CanErrorCountersChangeHandler_t handler,
    SilKit_HandlerId* outHandlerId);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_Experimental_CanController_AddErrorCountersChangeHandler_t)(
    SilKit_CanController* controller, void* context, SilKit_Experimental_CanErrorCountersChangeHandler_t handler,
    SilKit_HandlerId* outHandlerId);

/*! \brief Remove a \ref SilKit_Experimental_CanErrorCountersChangeHandler_t by SilKit_HandlerId on this controller
*
* \param controller The CAN controller for which the callback should be removed.
* \param handlerId Identifier of the callback to be removed. Obtained upon adding to respective handler.
*/
SilKitAPI SilKit_ReturnCode SilKitCALL SilKit_Experimental_CanController_RemoveErrorCountersChangeHandler(
    SilKit_CanController* controller, SilKit_HandlerId handlerId);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_Experimental_CanController_RemoveErrorCountersChangeHandler_t)(
    SilKit_CanController* controller, SilKit_HandlerId handlerId);

/*! \brief Request the transmission of a CanFrame with transmit options
*
* Like \ref SilKit_CanController_SendFrame, but with options for this transmit request.
*
* \param controller The CAN controller that should send the CAN frame.
* \param frame The CAN frame to transmit.
* \param transmitOptions The options of this transmit request.
* \param userContext A user provided context pointer, that is reobtained in the frame transmit handler.
*/
SilKitAPI SilKit_ReturnCode SilKitCALL SilKit_Experimental_CanController_SendFrameWithOptions(
    SilKit_CanController* controller, SilKit_CanFrame* frame,
    const SilKit_Experimental_CanTransmitOptions* transmitOptions, void* userContext);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_Experimental_CanController_SendFrameWithOptions_t)(
    SilKit_CanController* controller, SilKit_CanFrame* frame,
    const SilKit_Experimental_CanTransmitOptions* transmitOptions, void* userContext);

/*! \brief Configure the transmit queue of the controller
*
* Only applied by a network simulator. Like the baud rate, the configuration is only sent while a network simulator
* simulates the controller's network.
*
* \param controller The CAN controller whose transmit queue should be configured.
* \param configuration The transmit queue configuration.
*/
SilKitAPI SilKit_ReturnCode SilKitCALL SilKit_Experimental_CanController_SetTransmitQueueConfiguration(
    SilKit_CanController* controller, const SilKit_Experimental_CanTransmitQueueConfiguration* configuration);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_Experimental_CanController_SetTransmitQueueConfiguration_t)(
    SilKit_CanController* controller, const SilKit_Experimental_CanTransmitQueueConfiguration* configuration);

/*! \brief Get the current transmit and receive error counters of the controller
*
* The counters are the values of the last SilKit_Experimental_CanErrorCountersChangeEvent. They are 0 until the first
* change, and always 0 without a network simulator.
*
* \param controller The CAN controller whose error counters should be returned.
* \param outTransmitErrorCount Pointer that receives the transmit error counter (TEC).
* \param outReceiveErrorCount Pointer that receives the receive error counter (REC).
*/
SilKitAPI SilKit_ReturnCode SilKitCALL SilKit_Experimental_CanController_GetErrorCounters(
    SilKit_CanController* controller, uint32_t* outTransmitErrorCount, uint32_t* outReceiveErrorCount);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_Experimental_CanController_GetErrorCounters_t)(
    SilKit_CanController* controller, uint32_t* outTransmitErrorCount, uint32_t* outReceiveErrorCount);

/*! \brief Request the transmission of an error frame
*
* A network simulator reports the error frame to the other controllers and the result to the handlers added with
* \ref SilKit_Experimental_CanController_AddErrorFrameTransmitHandler. Without a network simulator, the controller must
* be started; the error frame is then delivered as requested to the error frame handlers of all controllers (as TX to
* the sender, as RX to the others), and reported as SilKit_CanTransmitStatus_Transmitted. It takes no bus time and does
* not change the error counters.
*
* \param controller The CAN controller that should send the error frame.
* \param errorFrame The error frame to transmit.
* \param userContext A user provided context pointer, that is reobtained in the error frame transmit handler.
*/
SilKitAPI SilKit_ReturnCode SilKitCALL SilKit_Experimental_CanController_SendErrorFrame(
    SilKit_CanController* controller, const SilKit_Experimental_CanErrorFrameRequest* errorFrame, void* userContext);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_Experimental_CanController_SendErrorFrame_t)(
    SilKit_CanController* controller, const SilKit_Experimental_CanErrorFrameRequest* errorFrame, void* userContext);

/*! \brief Register a callback for the results of the controller's error frame requests
*
* \param controller The CAN controller for which the callback should be registered.
* \param context The user provided context pointer, that is reobtained in the callback.
* \param handler The handler to be called with the result of an error frame request.
* \param outHandlerId The handler identifier that can be used to remove the callback.
*/
SilKitAPI SilKit_ReturnCode SilKitCALL SilKit_Experimental_CanController_AddErrorFrameTransmitHandler(
    SilKit_CanController* controller, void* context, SilKit_Experimental_CanErrorFrameTransmitHandler_t handler,
    SilKit_HandlerId* outHandlerId);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_Experimental_CanController_AddErrorFrameTransmitHandler_t)(
    SilKit_CanController* controller, void* context, SilKit_Experimental_CanErrorFrameTransmitHandler_t handler,
    SilKit_HandlerId* outHandlerId);

/*! \brief Remove a \ref SilKit_Experimental_CanErrorFrameTransmitHandler_t by SilKit_HandlerId on this controller
*
* \param controller The CAN controller for which the callback should be removed.
* \param handlerId Identifier of the callback to be removed. Obtained upon adding to respective handler.
*/
SilKitAPI SilKit_ReturnCode SilKitCALL SilKit_Experimental_CanController_RemoveErrorFrameTransmitHandler(
    SilKit_CanController* controller, SilKit_HandlerId handlerId);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_Experimental_CanController_RemoveErrorFrameTransmitHandler_t)(
    SilKit_CanController* controller, SilKit_HandlerId handlerId);

/*! \brief Register a callback for CAN frames together with their checksum fields
*
* Like \ref SilKit_CanController_AddFrameHandler; the checksum fields are only calculated by a network simulator, and
* validFields tells which of them are set.
*
* \param controller The CAN controller for which the callback should be registered.
* \param context The user provided context pointer, that is reobtained in the callback.
* \param handler The handler to be called on reception.
* \param directionMask A bit mask defining the transmit direction of the frames (rx/tx)
* \param outHandlerId The handler identifier that can be used to remove the callback.
*/
SilKitAPI SilKit_ReturnCode SilKitCALL SilKit_Experimental_CanController_AddFrameWithChecksumsHandler(
    SilKit_CanController* controller, void* context, SilKit_Experimental_CanFrameWithChecksumsHandler_t handler,
    SilKit_Direction directionMask, SilKit_HandlerId* outHandlerId);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_Experimental_CanController_AddFrameWithChecksumsHandler_t)(
    SilKit_CanController* controller, void* context, SilKit_Experimental_CanFrameWithChecksumsHandler_t handler,
    SilKit_Direction directionMask, SilKit_HandlerId* outHandlerId);

/*! \brief Remove a \ref SilKit_Experimental_CanFrameWithChecksumsHandler_t by SilKit_HandlerId on this controller
*
* \param controller The CAN controller for which the callback should be removed.
* \param handlerId Identifier of the callback to be removed. Obtained upon adding to respective handler.
*/
SilKitAPI SilKit_ReturnCode SilKitCALL SilKit_Experimental_CanController_RemoveFrameWithChecksumsHandler(
    SilKit_CanController* controller, SilKit_HandlerId handlerId);

typedef SilKit_ReturnCode(SilKitFPTR* SilKit_Experimental_CanController_RemoveFrameWithChecksumsHandler_t)(
    SilKit_CanController* controller, SilKit_HandlerId handlerId);


SILKIT_END_DECLS

#pragma pack(pop)
