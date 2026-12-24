.. include:: /substitutions.rst

.. _sec:cfg-participant-middleware:

.. |NormalOperationNotice| replace:: It is *not* required to set this field under normal circumstances.

===================================================
Middleware Configuration
===================================================

.. contents:: :local:
   :depth: 3

Overview
--------------------

The SIL Kit uses an internal middleware for message exchange.
This middleware is open source and included in the sources of the SIL Kit.

The middleware can be configured as follows.

Configuration
--------------------

For the initial discovery of the SIL Kit participants, the SIL Kit uses a central registry
process at a preconfigured hostname and port. By default, the registry is expected to be
running on 'localhost' listening on port 8500. These values can be changed via the
`RegistryUri`, for example:


.. code-block:: yaml

    Middleware:
      RegistryUri: silkit://localhost:8500
      ConnectAttempts: 1
      TcpNoDelay: true
      TcpQuickAck: false
      TcpSendBufferSize: 1024
      TcpReceiveBufferSize: 1024
      RegistryAsFallbackProxy: false
      ConnectTimeoutSeconds: 5.0
      EnableDomainSockets: false
      AcceptorUris:
        - tcp://0.0.0.0:0
        - local:///tmp/my.own.socket
      SharedMemory:
        Enabled: false
        MaxPoolSizeMiB: 256
        SpinMicroseconds: 0

.. list-table:: Middleware Configuration
   :widths: 15 85
   :header-rows: 1

   * - Property Name
     - Description

   * - RegistryUri
     - The URI used by participants when connecting to the SIL Kit Registry.
       By default, the registry is expected to be running on 'localhost' with port 8500.
       The URI uses a scheme of 'silkit', i.e., ``silkit://localhost:8500``.

   * - ConnectAttempts
     - Number of connects to the registry a participant should attempt before giving up and signaling an error.
       By default, only a single connect is attempted.

   * - TcpNoDelay
     - Setting this to ``true`` will set the ``TCP_NODELAY`` flag on TCP sockets, which disables Nagle's algorithm.
       This setting may have performance implications.

   * - TcpQuickAck
     - Enable the TCP_QUICKACK flag on TCP sockets (Linux only). Disables delayed
       acknowledges, at the cost of increased syscall overhead.

   * - TcpSendBufferSize
     - Sets the TCP send buffer size. Be careful when changing the OS defaults!

   * - TcpReceiveBufferSize
     - Sets the TCP receive buffer size. Be careful when changing the OS defaults!

   * - RegistryAsFallbackProxy
     - Disable using the registry as a proxy for participant-to-participant
       communication as a fallback, if the direct connection attempts fail.
       The feature is enabled by default and can be disabled explicitly via this
       field.
       |NormalOperationNotice|

   * - ConnectTimeoutSeconds
     - The timeout (in seconds) until a connection attempt is aborted or a handshake is considered failed.
       This timeout applies to each attempt (TCP, Local-Domain) individually.
       |NormalOperationNotice|

   * - EnableDomainSockets
     - By default, a participant connects to, and listens for connections on a local domain socket (in addition to TCP).
       Setting this flag to ``false`` disables connection attempts and listening for connections on domain sockets.
       This can be useful for testing and debugging.
       |NormalOperationNotice|

   * - AcceptorUris
     - Overwrite the default acceptor URIs of the participant. The configuration
       field exists to support more complicated network setups, where the
       listening ports of the participant must have a known, fixed port number
       and address.
       This field expects a list of strings.

       Each string identifies a socket endpoint used to listen for incoming connections, for TCP or local domain sockets.

       * ``tcp://<ip>:<port>``, e.g.,

         * ``tcp://10.123.15.33:36812`` to listen on ``10.123.15.33`` for incoming TCP connections on port ``36812``
         * ``tcp://[::]:33445`` to listen for connections on any IPv6 address of the host on port ``33445``

       * ``local://<path>``, e.g.,

         * ``local:///tmp/my.socket`` to listen on a local domain socket identified by the path ``/tmp/my.socket``

       |NormalOperationNotice|

   * - SharedMemory
     - Exchange messages through shared memory with participants on the same host.
       See :ref:`sec:cfg-participant-middleware-shared-memory`.

.. _sec:cfg-participant-middleware-shared-memory:

Shared Memory
~~~~~~~~~~~~~

Participants on the same host can exchange messages through shared memory instead of sockets.
This increases the throughput and reduces the CPU time, above all for payloads of several KiB and more, and for many
receivers of the same data.

Shared memory is used between two participants if both of them enable it and support it.
All others, e.g., participants on other hosts, of older versions, or without this setting, continue to use sockets,
also within the same simulation.
The connection to the registry, and connections that the registry proxies, always use sockets.
Applications do not have to be changed.

.. list-table:: Shared Memory Configuration
   :widths: 15 85
   :header-rows: 1

   * - Property Name
     - Description

   * - Enabled
     - Set to ``true`` to use shared memory. The default is ``false``.

   * - MaxPoolSizeMiB
     - The most memory, in MiB, that this participant uses for the payloads it sends. The default is ``256``.
       The memory grows on demand. If it is exhausted, for example because a receiver is slow, further large payloads are
       sent through the socket.
       In a 32-bit process, at most 128 MiB are used.

   * - SpinMicroseconds
     - How long, in microseconds, a participant actively waits for the next message before it sleeps.
       This reduces the latency considerably, but occupies a CPU core of each participant while it waits.
       It only does so while messages are exchanged in both directions, not to receive a stream of messages.
       Use it only if there are more cores than participants. The default is ``0``, i.e., it sleeps at once.

.. admonition:: Note

   - In a container, ``/dev/shm`` is often limited to 64 MiB. If there is not enough space, participants continue with
     sockets. Participants in different containers can only use shared memory if they share ``/dev/shm``.
   - On Windows, participants can only use shared memory if they run in the same session.
     In particular, a Windows service and an interactive application use sockets.
