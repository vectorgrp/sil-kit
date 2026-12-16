.. include:: /substitutions.rst

CAN C API
----------

.. contents::
   :local:
   :depth: 3

CAN Controller
~~~~~~~~~~~~~~~

**A CAN controller is created and configured with the following functions:**

.. doxygenfunction:: SilKit_CanController_Create
.. doxygenfunction:: SilKit_CanController_SetBaudRate

**Its status can be controlled with the functions:**

.. doxygenfunction:: SilKit_CanController_Start
.. doxygenfunction:: SilKit_CanController_Stop
.. doxygenfunction:: SilKit_CanController_Reset
.. doxygenfunction:: SilKit_CanController_Sleep

**The controller can send frames with:**

.. doxygenfunction:: SilKit_CanController_SendFrame

**The following set of functions can be used to add and remove event handlers on the controller:**

.. doxygenfunction:: SilKit_CanController_AddFrameTransmitHandler
.. doxygenfunction:: SilKit_CanController_AddFrameHandler
.. doxygenfunction:: SilKit_CanController_AddStateChangeHandler
.. doxygenfunction:: SilKit_CanController_AddErrorStateChangeHandler
.. doxygenfunction:: SilKit_CanController_RemoveFrameTransmitHandler
.. doxygenfunction:: SilKit_CanController_RemoveFrameHandler
.. doxygenfunction:: SilKit_CanController_RemoveStateChangeHandler
.. doxygenfunction:: SilKit_CanController_RemoveErrorStateChangeHandler

**The following experimental functions are only effective with a network simulator, except for SilKit_Experimental_CanController_SendErrorFrame, which also works without one (cf. the CAN Service API):**

.. doxygenfunction:: SilKit_Experimental_CanController_SendFrameWithOptions
.. doxygenfunction:: SilKit_Experimental_CanController_SetTransmitQueueConfiguration
.. doxygenfunction:: SilKit_Experimental_CanController_SendErrorFrame
.. doxygenfunction:: SilKit_Experimental_CanController_GetErrorCounters
.. doxygenfunction:: SilKit_Experimental_CanController_AddErrorFrameHandler
.. doxygenfunction:: SilKit_Experimental_CanController_RemoveErrorFrameHandler
.. doxygenfunction:: SilKit_Experimental_CanController_AddErrorCountersChangeHandler
.. doxygenfunction:: SilKit_Experimental_CanController_RemoveErrorCountersChangeHandler
.. doxygenfunction:: SilKit_Experimental_CanController_AddErrorFrameTransmitHandler
.. doxygenfunction:: SilKit_Experimental_CanController_RemoveErrorFrameTransmitHandler
.. doxygenfunction:: SilKit_Experimental_CanController_AddFrameWithChecksumsHandler
.. doxygenfunction:: SilKit_Experimental_CanController_RemoveFrameWithChecksumsHandler

Data Structures
~~~~~~~~~~~~~~~

.. doxygenstruct:: SilKit_CanFrame
   :members:

.. doxygenstruct:: SilKit_CanFrameEvent
   :members:

.. doxygenstruct:: SilKit_CanFrameTransmitEvent
   :members:

.. doxygenstruct:: SilKit_CanStateChangeEvent
   :members:

.. doxygenstruct:: SilKit_CanErrorStateChangeEvent
   :members:

.. doxygenstruct:: SilKit_Experimental_CanErrorFrameEvent
   :members:

.. doxygenstruct:: SilKit_Experimental_CanErrorFrameRequest
   :members:

.. doxygenstruct:: SilKit_Experimental_CanErrorFrameTransmitEvent
   :members:

.. doxygenstruct:: SilKit_Experimental_CanErrorCountersChangeEvent
   :members:

.. doxygenstruct:: SilKit_Experimental_CanFrameEventWithChecksums
   :members:

.. doxygenstruct:: SilKit_Experimental_CanTransmitOptions
   :members:

.. doxygenstruct:: SilKit_Experimental_CanTransmitQueueConfiguration
   :members:

Enumerations and Typedefs
~~~~~~~~~~~~~~~~~~~~~~~~~

.. doxygentypedef:: SilKit_CanFrameFlag
.. doxygendefine:: SilKit_CanFrameFlag_ide
.. doxygendefine:: SilKit_CanFrameFlag_rtr
.. doxygendefine:: SilKit_CanFrameFlag_fdf
.. doxygendefine:: SilKit_CanFrameFlag_brs
.. doxygendefine:: SilKit_CanFrameFlag_esi
.. doxygendefine:: SilKit_CanFrameFlag_xlf
.. doxygendefine:: SilKit_CanFrameFlag_sec

.. doxygentypedef:: SilKit_CanTransmitStatus
.. doxygendefine:: SilKit_CanTransmitStatus_Transmitted
.. doxygendefine:: SilKit_CanTransmitStatus_Canceled
.. doxygendefine:: SilKit_CanTransmitStatus_TransmitQueueFull
.. doxygendefine:: SilKit_CanTransmitStatus_TransmitFailed
.. doxygendefine:: SilKit_CanTransmitStatus_InvalidFrame
.. doxygendefine:: SilKit_CanTransmitStatus_DefaultMask

.. doxygentypedef:: SilKit_Experimental_CanErrorType
.. doxygentypedef:: SilKit_Experimental_CanErrorSide
.. doxygentypedef:: SilKit_Experimental_CanTransmitQueueMode
.. doxygentypedef:: SilKit_Experimental_CanChecksumFields
.. doxygendefine:: SilKit_Experimental_CanChecksumField_Crc
.. doxygendefine:: SilKit_Experimental_CanChecksumField_Pcrc
.. doxygendefine:: SilKit_Experimental_CanChecksumField_Sbc
.. doxygendefine:: SilKit_Experimental_CanChecksumField_SbcParity
.. doxygendefine:: SilKit_Experimental_CanChecksumField_Fcp
