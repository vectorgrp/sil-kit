.. include:: /substitutions.rst

.. _chap:can-service-api:

===================
CAN Service API
===================

.. Macros for docs use
.. |IParticipant| replace:: :cpp:class:`IParticipant<SilKit::IParticipant>`
.. |CreateCanController| replace:: :cpp:func:`CreateCanController<SilKit::IParticipant::CreateCanController()>`
.. |ICanController| replace:: :cpp:class:`ICanController<SilKit::Services::Can::ICanController>`

.. |SendFrame| replace:: :cpp:func:`SendFrame()<SilKit::Services::Can::ICanController::SendFrame>`
.. |AddFrameTransmitHandler| replace:: :cpp:func:`AddFrameTransmitHandler()<SilKit::Services::Can::ICanController::AddFrameTransmitHandler>`
.. |AddStateChangeHandler| replace:: :cpp:func:`AddStateChangeHandler()<SilKit::Services::Can::ICanController::AddStateChangeHandler>`
.. |AddErrorStateChangeHandler| replace:: :cpp:func:`AddErrorStateChangeHandler()<SilKit::Services::Can::ICanController::AddErrorStateChangeHandler>`
.. |AddFrameHandler| replace:: :cpp:func:`AddFrameHandler()<SilKit::Services::Can::ICanController::AddFrameHandler>`
.. |RemoveFrameTransmitHandler| replace:: :cpp:func:`RemoveFrameTransmitHandler()<SilKit::Services::Can::ICanController::RemoveFrameTransmitHandler>`
.. |RemoveStateChangeHandler| replace:: :cpp:func:`RemoveStateChangeHandler()<SilKit::Services::Can::ICanController::RemoveStateChangeHandler>`
.. |RemoveErrorStateChangeHandler| replace:: :cpp:func:`RemoveErrorStateChangeHandler()<SilKit::Services::Can::ICanController::RemoveErrorStateChangeHandler>`
.. |RemoveFrameHandler| replace:: :cpp:func:`RemoveFrameHandler()<SilKit::Services::Can::ICanController::RemoveFrameHandler>`
.. |Start| replace:: :cpp:func:`Start()<SilKit::Services::Can::ICanController::Start>`
.. |Stop| replace:: :cpp:func:`Stop()<SilKit::Services::Can::ICanController::Stop>`
.. |Reset| replace:: :cpp:func:`Reset()<SilKit::Services::Can::ICanController::Reset>`
.. |SetBaudRate| replace:: :cpp:func:`ICanController::SetBaudRate()<SilKit::Services::Can::ICanController::SetBaudRate>`

.. |CanFrame| replace:: :cpp:class:`CanFrame<SilKit::Services::Can::CanFrame>`
.. |CanFrameEvent| replace:: :cpp:class:`CanFrameEvent<SilKit::Services::Can::CanFrameEvent>`
.. |CanFrameTransmitEvent| replace:: :cpp:class:`CanFrameTransmitEvent<SilKit::Services::Can::CanFrameTransmitEvent>`
.. |CanStateChangeEvent| replace:: :cpp:class:`CanStateChangeEvent<SilKit::Services::Can::CanStateChangeEvent>`
.. |CanErrorStateChangeEvent| replace:: :cpp:class:`CanErrorStateChangeEvent<SilKit::Services::Can::CanErrorStateChangeEvent>`

.. |CanControllerState| replace:: :cpp:enum:`CanControllerState<SilKit::Services::Can::CanControllerState>`
.. |CanErrorState| replace:: :cpp:enum:`CanErrorState<SilKit::Services::Can::CanErrorState>`
.. |CanFrameFlag| replace:: :cpp:class:`CanFrame::CanFrameFlag<SilKit::Services::Can::CanFrame::CanFrameFlag>`
.. |CanTransmitStatus| replace:: :cpp:enum:`CanTransmitStatus<SilKit::Services::Can::CanTransmitStatus>`

.. |Transmitted| replace:: :cpp:enumerator:`CanTransmitStatus::Transmitted<SilKit::Services::Can::Transmitted>`
.. |Canceled| replace:: :cpp:enumerator:`CanTransmitStatus::Canceled<SilKit::Services::Can::Canceled>`
.. |TransmitQueueFull| replace:: :cpp:enumerator:`CanTransmitStatus::TransmitQueueFull<SilKit::Services::Can::TransmitQueueFull>`
.. |DuplicatedTransmitId| replace:: :cpp:enumerator:`CanTransmitStatus::DuplicatedTransmitId<SilKit::Services::Can::DuplicatedTransmitId>`
.. |TransmitFailed| replace:: :cpp:enumerator:`CanTransmitStatus::TransmitFailed<SilKit::Services::Can::TransmitFailed>`
.. |InvalidFrame| replace:: :cpp:enumerator:`CanTransmitStatus::InvalidFrame<SilKit::Services::Can::InvalidFrame>`

.. |HandlerId| replace:: :cpp:class:`HandlerId<SilKit::Services::HandlerId>`

.. |_| unicode:: 0xA0 
   :trim:

.. contents::
   :local:
   :depth: 3


.. highlight:: cpp

Using the CAN Controller
-------------------------

The CAN Service API provides a CAN bus abstraction through the |ICanController| interface.
A CAN controller is created by calling |CreateCanController| given a controller name and network 
name::

  auto* canController = participant->CreateCanController("CAN1", "CAN");

CAN controllers will only communicate within the same network.

Sending CAN Frames
~~~~~~~~~~~~~~~~~~

Data is transferred in the form of a |CanFrame| and received as a |CanFrameEvent|. 
To send a |CanFrame|, it must be set up with a CAN ID and the data to be transmitted. 
Furthermore, valid |CanFrameFlag| must be set.
The |CanFrame| struct allows any payload size via its dataField member, messages that exceed CAN/CAN FD limits are 
passed through unchanged.
The following snippet shows how to send a CAN FD frame::

  // Prepare a CAN message with id 0x17
  CanFrame canFrame;
  canFrame.canId = 3;
  canFrame.flags = static_cast<CanFrameFlagMask>(CanFrameFlag::Fdf)  // FD Format Indicator
                 | static_cast<CanFrameFlagMask>(CanFrameFlag::Brs); // Bit Rate Switch (for FD Format only)
  canFrame.dataField = {'d', 'a', 't', 'a', 0, 1, 2, 3};

  canController.SendFrame(canFrame);

Transmission Acknowledgement
~~~~~~~~~~~~~~~~~~~~~~~~~~~~

To be notified of the success or failure of the transmission, a ``FrameTransmitHandler`` can be registered using
|AddFrameTransmitHandler|::

  auto frameTransmitHandler = [](ICanController*, const CanFrameTransmitEvent& frameTransmitEvent) 
  {
    // Handle frameTransmitEvent
  };
  canController->AddFrameTransmitHandler(frameTransmitHandler);

An optional second parameter of |AddFrameTransmitHandler| allows specifying the status (|Transmitted|, ...) of the
|CanFrameTransmitEvent| to be received. By default, each status is enabled.

.. admonition:: Note

  In a simple simulation without the network simulator, the |CanTransmitStatus| of the |CanFrameTransmitEvent| will
  always be |Transmitted|. If a detailed simulation is used, the network simulator can also report a failed
  transmission: |TransmitQueueFull| if the transmit queue overflows, |Canceled| if the request was removed from the
  transmit queue, |TransmitFailed| if the frame was not transmitted within its maximum number of transmit attempts,
  and |InvalidFrame| if the frame is not valid on the simulated bus and was not sent.

Receiving CAN Frame Events
~~~~~~~~~~~~~~~~~~~~~~~~~~

A |CanFrame| is received as a |CanFrameEvent| consisting of a ``transmitId`` used to identify the acknowledgment of the 
frame, a timestamp and the actual |CanFrame|. The handler is called whenever a |CanFrame| is received::

  auto frameHandler = [](ICanController*, const CanFrameEvent& frameEvent) 
  {
    // Handle frameEvent
  };
  canController->AddFrameHandler(frameHandler);

An optional second parameter of |AddFrameHandler| allows specifying the direction (TX, RX, TX/RX) of the CAN frames to 
be received.
By default, only frames of RX direction are handled.

Receiving State Change Events
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

To receive changes of the |CanControllerState|,
a ``StateChangeHandler`` must be registered using |AddStateChangeHandler|::

  auto stateChangedHandler = [](ICanController*, const CanStateChangeEvent& stateChangeEvent) 
  {
    // Handle stateChangeEvent;
  };
  canController->AddStateChangeHandler(stateChangedHandler);

Similarly, changes in the |CanErrorState| can be tracked with |AddErrorStateChangeHandler|.

Initialization
~~~~~~~~~~~~~~

A CAN controller's baud rate must first be configured by passing a value to |SetBaudRate|.
Then, the controller must be started explicitly by calling |Start|. Now the controller can be used.
Additional control commands are |Stop| and |Reset|.

The following example configures a CAN controller with a baud rate of 10'000 baud for regular CAN messages and a baud 
rate of 1'000'000 baud for CAN |_| FD messages and 1'000'000 baud for CAN |_| XL, respectively. Then, the controller
is started::

    canController->SetBaudRate(10000, 1000000, 1000000);
    canController->Start();

.. admonition:: Note

   Both |SetBaudRate| and |Start| should be called in the lifecycle service's 
   :cpp:func:`communication ready handler<SilKit::Core::synd::ILifecycleService::SetCommunicationReadyHandler()>`.
   Otherwise, it is not guaranteed that all participants are already connected, which can cause the call to have no 
   effect.

Network Simulator Features (experimental)
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The following functions are only effective if a network simulator simulates the CAN network. They reside in the
``SilKit::Experimental::Services::Can`` namespace, are declared in
``silkit/experimental/services/can/CanControllerExtensions.hpp``, and might be changed or removed in future versions.

- ``SendFrame(canController, frame, transmitOptions)`` sends a frame with |_| ``CanTransmitOptions``.
  ``maxTransmitAttempts`` limits the number of transmit attempts; ``1`` sends the frame as one-shot. If all attempts
  fail, the frame is reported with |TransmitFailed|. ``0`` (the default) retries until the frame is transmitted.
- ``SetTransmitQueueConfiguration(canController, configuration)`` selects the order in which the controller's
  pending frames are sent and limits the number of pending frames. With ``CanTransmitQueueMode::PriorityByCanId``,
  the frame with the lowest CAN ID is sent first; with ``CanTransmitQueueMode::Fifo``, the controller's frames are sent
  in the order of their transmit requests. Between controllers, CAN arbitration (lowest CAN ID first) still applies.
  Like |SetBaudRate|, it should be called in the communication ready handler.
- ``AddErrorFrameHandler`` notifies about error frames on the bus: the type and position of the error, whether this
  controller sent the error flag, whether the transmitter or a receiver of the affected frame sent it, and the affected
  frame itself. Error frames on the bus are only reported by a network simulator.
- ``AddErrorCountersChangeHandler`` notifies about changes of the controller's transmit and receive error counters,
  together with their previous values. ``GetErrorCounters`` returns the counters of the last change: 0 until the first
  change, and always 0 without a network simulator.
- ``SendErrorFrame(canController, errorFrame, userContext)`` sends an error frame, like CAPL's ``output(errorFrame)``.
  The ``CanErrorFrameRequest`` sets the error details that the other controllers see in their error frame events.
  ``AddErrorFrameTransmitHandler`` reports whether the error frame was sent, together with the ``userContext``.
  Without a network simulator, the controller must be started; the error frame is then delivered as requested to the
  error frame handlers (as TX to the sender, as RX to the others) and reported as |Transmitted|. It takes no bus time
  and does not change the error counters.
- ``AddFrameWithChecksumsHandler`` works like |AddFrameHandler|, and also reports the checksum fields of the
  transmission as calculated by the network simulator: ``crc``, ``pcrc`` (XL format only), ``sbc`` and ``sbcParity``
  (FD and XL format only) and ``fcp`` (XL format only). ``validFields`` tells which fields were calculated, cf.
  ``CanFrameChecksums::IsValid``; a field that is not valid is 0. Without a network simulator, no field is valid.

::

    using namespace SilKit::Experimental::Services::Can;

    CanTransmitOptions oneShot{};
    oneShot.maxTransmitAttempts = 1;
    SendFrame(canController, canFrame, oneShot);

    AddErrorCountersChangeHandler(canController, [](ICanController*, const CanErrorCountersChangeEvent& event) {
        // Handle event.transmitErrorCount and event.receiveErrorCount (and their previous values)
    });

The experimental API is defined as follows:

.. doxygenfunction:: SilKit::Experimental::Services::Can::SendFrame
.. doxygenfunction:: SilKit::Experimental::Services::Can::SetTransmitQueueConfiguration
.. doxygenfunction:: SilKit::Experimental::Services::Can::AddErrorFrameHandler
.. doxygenfunction:: SilKit::Experimental::Services::Can::RemoveErrorFrameHandler
.. doxygenfunction:: SilKit::Experimental::Services::Can::AddErrorCountersChangeHandler
.. doxygenfunction:: SilKit::Experimental::Services::Can::RemoveErrorCountersChangeHandler
.. doxygenfunction:: SilKit::Experimental::Services::Can::GetErrorCounters
.. doxygenfunction:: SilKit::Experimental::Services::Can::SendErrorFrame
.. doxygenfunction:: SilKit::Experimental::Services::Can::AddErrorFrameTransmitHandler
.. doxygenfunction:: SilKit::Experimental::Services::Can::RemoveErrorFrameTransmitHandler
.. doxygenfunction:: SilKit::Experimental::Services::Can::AddFrameWithChecksumsHandler
.. doxygenfunction:: SilKit::Experimental::Services::Can::RemoveFrameWithChecksumsHandler
.. doxygenstruct:: SilKit::Experimental::Services::Can::CanTransmitOptions
   :members:
.. doxygenstruct:: SilKit::Experimental::Services::Can::CanTransmitQueueConfiguration
   :members:
.. doxygenstruct:: SilKit::Experimental::Services::Can::CanErrorFrameEvent
   :members:
.. doxygenstruct:: SilKit::Experimental::Services::Can::CanErrorCountersChangeEvent
   :members:
.. doxygenstruct:: SilKit::Experimental::Services::Can::CanErrorCounters
   :members:
.. doxygenstruct:: SilKit::Experimental::Services::Can::CanErrorFrameRequest
   :members:
.. doxygenstruct:: SilKit::Experimental::Services::Can::CanErrorFrameTransmitEvent
   :members:
.. doxygenstruct:: SilKit::Experimental::Services::Can::CanFrameEventWithChecksums
   :members:
.. doxygenstruct:: SilKit::Experimental::Services::Can::CanFrameChecksums
   :members:
.. doxygenenum:: SilKit::Experimental::Services::Can::CanTransmitQueueMode
.. doxygenenum:: SilKit::Experimental::Services::Can::CanChecksumField
.. doxygenenum:: SilKit::Experimental::Services::Can::CanErrorType
.. doxygenenum:: SilKit::Experimental::Services::Can::CanErrorSide

Managing the Event Handlers
~~~~~~~~~~~~~~~~~~~~~~~~~~~

Adding a handler will return a |HandlerId|. This ID can be used to remove the handler via:

- |RemoveFrameTransmitHandler|
- |RemoveStateChangeHandler|
- |RemoveErrorStateChangeHandler|
- |RemoveFrameHandler|

API and Data Type Reference
---------------------------
CAN Controller API
~~~~~~~~~~~~~~~~~~
.. doxygenclass:: SilKit::Services::Can::ICanController
   :members:

Data Structures
~~~~~~~~~~~~~~~
.. doxygenstruct:: SilKit::Services::Can::CanFrame
   :members:
.. doxygenstruct:: SilKit::Services::Can::CanFrameEvent
   :members:
.. doxygenstruct:: SilKit::Services::Can::CanFrameTransmitEvent
   :members:
.. doxygenstruct:: SilKit::Services::Can::CanStateChangeEvent
   :members:
.. doxygenstruct:: SilKit::Services::Can::CanErrorStateChangeEvent
   :members:

Enumerations and Typedefs
~~~~~~~~~~~~~~~~~~~~~~~~~

.. doxygenenum:: SilKit::Services::Can::CanControllerState
.. doxygenenum:: SilKit::Services::Can::CanErrorState
.. doxygenenum:: SilKit::Services::Can::CanFrameFlag
.. doxygenenum:: SilKit::Services::Can::CanTransmitStatus

Usage Examples
--------------

This section contains complete examples that demonstrate the use of the CAN controller and the interaction between
two or more controllers.

Although the CAN controllers would typically belong to different participants and reside in different 
processes, their interaction is shown sequentially here to demonstrate cause and effect.

Assumptions:

- Variables ``canReceiver`` and ``canSender`` are of type |ICanController|.
- All CAN controllers use the same CAN network.

Simple CAN Sender / Receiver Example
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

This example shows a successful data transfer from one CAN controller to another CAN controller connected on the same 
CAN network.

.. literalinclude::
   /code-samples/can/CAN_Sender_Receiver.cpp
   :language: cpp
