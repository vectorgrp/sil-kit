# [5.0.10] - UNRELEASED

## Fixed

- `sil-kit-registry` exits with an error (exit code `-3`) if it cannot listen on its TCP port, e.g., because another
  registry or process uses the port. Before, it fell back to local-domain sockets only, reported that it was
  listening on the URI, and kept running, unreachable over TCP. The Windows service now fails to start in this case,
  instead of running without a TCP socket. A registry created through the library API keeps the fallback.
