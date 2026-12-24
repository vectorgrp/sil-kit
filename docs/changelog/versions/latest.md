# [5.0.10] - UNRELEASED

## Added

- Participants on the same host can exchange messages through shared memory instead of sockets, which is faster above all
  for payloads of several KiB and more, and for many receivers. It is off by default and used between participants that
  both set `Middleware/SharedMemory/Enabled`; all others continue to use sockets. Applications need no changes.

## Changed

- Payloads of 1 KiB and more are copied less often between participants: the sender writes them to the socket without
  serializing them into an intermediate buffer first, and the receiver reads messages larger than 4 KiB directly into
  their final buffer. The network format is unchanged.

## Fixed

- `sil-kit-registry` exits with an error (exit code `-3`) if it cannot listen on its TCP port, e.g., because another
  registry or process uses the port. Before, it fell back to local-domain sockets only, reported that it was
  listening on the URI, and kept running, unreachable over TCP. The Windows service now fails to start in this case,
  instead of running without a TCP socket. A registry created through the library API keeps the fallback.
