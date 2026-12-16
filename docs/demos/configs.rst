=================================
Sample participant configurations
=================================

The following sample participant configurations are available:

``FileLog_Trace.silkit.yaml``
	Log to a file with ``Level: Trace``.

``FileLog_Trace_FromRemotes.silkit.yaml``
	Log to file with ``Level: Trace`` from participants that use a Sink of ``Type: Remote``.

``FlexrayColdstartHelper.silkit.yaml``
	The FlexRay controller of ``SilKitDemoFlexrayNode0`` as a coldstart helper, see :ref:`sec:flexray-coldstart-helper`.
	Logs to Stdout with ``Level: Info``.

``Stdout_Info.silkit.yaml``
	Log to Stdout with ``Level: Info``.

``Trace_ToRemote.silkit.yaml``
	Log to Remote with ``Level: Info``. 
	Participants that specify ``LogFromRemotes: True`` will receive the log messages.
