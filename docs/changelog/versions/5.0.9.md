# [5.0.9] - 2026-12-18

## Added

- Demos: a Docker sample in `Demos/docker` runs the communication demos, except FlexRay, in one simulation with the
  registry, the system controller and each participant in its own container, using Docker Compose. Its image takes
  SIL Kit from a release package or another package, or builds it from the sources, e.g., for arm64. See "Demos in
  Containers" in the documentation. The pull request CI runs it with the package of its Linux build.
- Experimental service discovery API: observe the user-facing services of all participants in a simulation, without
  any configuration on the observed participants. It reports bus controllers, publishers/subscribers, RPC
  clients/servers, network simulator links, pub/sub and RPC matches (with the peer's identity), and each
  participant's lifecycle and time sync services.
  - C API (`silkit/capi/ServiceDiscovery.h`): `SilKit_Experimental_ServiceDiscovery_Create` and
    `SilKit_Experimental_ServiceDiscovery_SetServiceDiscoveryHandler`.
  - C++ API: `SilKit::Experimental::Participant::CreateServiceDiscovery`.
  - The first call that sets the handler replays the services already known, before it returns. Later calls replace
    the handler.
- `config`: the new option `Experimental.UseReceiveBufferPool` (default `true`) can be set to `false` to allocate a
  fresh buffer per received message. A payload used after its handler returned then becomes a use-after-free that
  memory checkers such as AddressSanitizer report. Intended for diagnosis.
- `Release`: Ubuntu 20.04 x86_64 tarball and `deb` packages, RHEL 7 x86_64 tarball, RHEL 8 x86_64 and aarch64 tarballs.

## Changed

- Performance: fewer payload copies and allocations on the send and receive path. Fan-out to several peers
  serializes a message once instead of once per peer, and up to 16 queued messages are gathered into one write.
  With 10 byte payloads between two participants, this saves about 17% of the instructions and 46% of the allocations
  per message. The public API, the ABI and the wire format don't change.
  - Payloads passed to message handlers, e.g., `DataMessageEvent::data`, are only valid until the handler returns, as
    before. A payload that is used after its handler returned may now read the bytes of a later message. Copy the
    payload to keep it. See `Experimental.UseReceiveBufferPool` to find such uses.
- Documentation: the online documentation has a version drop-down and shows a banner on pages of older releases.
- `demos`: the `SilKit-Demos` folder of a release package now contains a `CMakePresets.json` with
  presets for the architecture of the package only (`x64-release`/`x64-debug` or
  `x86-release`/`x86-debug` on Windows, `release`/`debug` on Linux). Visual Studio ("Open Folder")
  and VS Code therefore configure the demos for the architecture of the pre-built SIL Kit, instead
  of possibly choosing a 32-bit build for a 64-bit package.
- `demos`: the FlexRay demo's Node0 can act as a coldstart helper for a cluster with only one coldstart
  node. Its FlexRay parameters come from the participant configuration (sample
  `configs/FlexrayColdstartHelper.silkit.yaml`). The new options `--no-wakeup` and `--no-tx-buffers` skip the
  wakeup and the demo's own Tx buffers. Without them, the demo behaves as before.
- `SilKitVersionMacros.h` is now committed to the source tree instead of being generated at CMake configure time.
  It is the single source of truth for the version numbers; `SilKitVersion.cmake` reads them from it.
  `SilKit/ci/bump_version.py` bumps the version and rotates the changelog. See `docs/development/release.md`.
- The build number, git hash and pre-release suffix are build-time settings (`cmake -DSILKIT_BUILD_NUMBER=N`,
  `-DSILKIT_BUILD_GIT_HASH=<hash>`, `-DSILKIT_VERSION_SUFFIX=rc1`). The git hash defaults to `git rev-parse HEAD`.
  The installed `SilKitVersionMacros.h` only carries fallbacks for these three; query them at runtime via
  `SilKit::Version` or the C API instead.
- `config`: the YAML/JSON (de)serialization moved into `SilKitConfig/`, a header-only library that doesn't
  depend on SIL Kit and can be copied into other projects (`add_subdirectory(SilKitConfig)`, target
  `SilKitConfig::SilKitConfig`). rapidyaml moved with it, from `ThirdParty/rapidyaml` to
  `SilKitConfig/ThirdParty/rapidyaml`; the `rapidyaml` target keeps its name. The `SilKit-Source` folder of a
  release package contains `SilKitConfig/`; the headers, libraries and CMake package of a release don't change.
  - A YAML syntax error in a configuration is reported as a `SilKit::ConfigurationError` that starts with the
    line and column, and rapidyaml no longer prints it to stderr as well.
- Switching between `SetSimulationStepHandler` and `SetSimulationStepHandlerAsync` is now rejected once
  `StartLifecycle()` has been called (`SilKit::StateError`, `SilKit_ReturnCode_WRONGSTATE` in the C API). Setting
  another handler of the same kind at runtime, e.g., to change the step size, remains possible.
- `Release`: Ubuntu packages are tarballs instead of zip archives.

## Fixed

- `cmake`: a SIL Kit build directory works with `find_package(SilKit CONFIG)`, without installing: point
  `SilKit_DIR` to `<build directory>/SilKit`. The exported `SilKitTargets.cmake` was written to another folder
  than the `SilKitConfig.cmake` that includes it.
- Windows: local-domain socket files (`*.silkit`) of killed processes no longer pile up in the temp directory.
  The default socket files now live in `%TEMP%\SilKit\`, and each process removes stale files from there on startup.
  A participant and registry of different versions connect to each other over TCP instead of the local-domain
  socket. Fixes [#433](https://github.com/vectorgrp/sil-kit/issues/433).
  - Files left in `%TEMP%` by earlier versions are not removed. Delete them once with `del %TEMP%\*.silkit` while
    no SIL Kit process is running.
  - A second registry started on the same URI from the same working directory no longer takes over the first
    registry's local-domain socket. It fails to open its own instead.
- If no local-domain socket path fits into the temporary directory (path too long), participants and the registry
  now fall back to TCP with a warning. Before, `JoinSimulation` failed, even with `EnableDomainSockets: false`.
- Windows: local-domain sockets now work if the temporary directory path contains non-ASCII characters. Before,
  the socket could not be opened, and the participant fell back to TCP.
- LIN: `SendDynamicResponse` now throws a `SilKit::StateError`, as documented, if the controller was not initialized using `InitDynamic`. Previously, the call was silently processed.
- LIN: Calling a master-only method on a slave, or a method that is not available after `InitDynamic`, now throws a
  `SilKit::StateError` (`SilKit_ReturnCode_WRONGSTATE` in the C API), as documented. Previously, a plain
  `SilKit::SilKitError` was thrown (`SilKit_ReturnCode_UNSPECIFIEDERROR`).
- `tracing`: if the MDF extension cannot create a trace sink or open a replay file (e.g., no license was found),
  creating the participant now fails with a `SilKit::ExtensionError`. Before, the participant crashed.
- With message aggregation (`Experimental.TimeSynchronization.EnableMessageAggregation`), a message that is not
  aggregated could overtake aggregated messages sent before it that were still waiting to be flushed.
- Time synchronization: fixed a data race when an async simulation step handler was set again from a user thread.
- Registering a service discovery handler from within a service discovery handler now throws a
  `SilKit::StateError`. Before, it modified the list of handlers while that list was being iterated.
- `config`: `SilKit_ParticipantConfiguration_ToJson` and the `SilKit/Participant/JsonConfig` metric now
  contain a logging sink's `Format`, if it differs from the default of the sink type, and its
  `Experimental/EnabledTopics` and `Experimental/DisabledTopics`. Previously, they were dropped, so reading
  the JSON again gave a different logging configuration, e.g., a File sink with `Format: Simple` came back
  as `Json`.
- Registry: with a `--dashboard-uri` that cannot be reached, the registry no longer crashes on Windows when it is
  stopped with Ctrl+C (exit code `0xC0000005` or `0xC0000409` instead of 0). The dashboard's worker thread logged
  through the registry's logger after the registry had destroyed it.
