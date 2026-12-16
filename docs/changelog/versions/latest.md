# [5.1.0] - UNRELEASED

## Added

- CAN: `CanTransmitStatus::TransmitFailed` and `CanTransmitStatus::InvalidFrame` (`SilKit_CanTransmitStatus_TransmitFailed`,
  `SilKit_CanTransmitStatus_InvalidFrame`), reported by a network simulator if a frame was not transmitted within its
  maximum number of transmit attempts or cannot be sent on the bus. Both are part of the default transmit status mask.
- CAN (experimental), in `SilKit::Experimental::Services::Can`, with the matching `SilKit_Experimental_CanController_*`
  C functions; except for `SendErrorFrame`, these only take effect with a network simulator:
  - `SendFrame` with `CanTransmitOptions` (maximum number of transmit attempts, e.g., one-shot).
  - `SetTransmitQueueConfiguration` (transmit queue mode and limit).
  - `AddErrorFrameHandler` for error frames, with the error side and the affected frame.
  - `AddErrorCountersChangeHandler` for changes of the error counters and their previous values, and
    `GetErrorCounters` for the counters of the last change.
  - `SendErrorFrame` to send an error frame, like CAPL's `output(errorFrame)`, with `AddErrorFrameTransmitHandler` for
    the result. Without a network simulator, the error frame is delivered as requested to the error frame handlers of
    all controllers and reported as transmitted.
  - `AddFrameWithChecksumsHandler` for frames with the checksum fields of their transmission (CRC, preface CRC, stuff
    bit count and its parity, format check pattern); `CanFrameChecksums::validFields` tells which fields were
    calculated, none without a network simulator.
- Network Simulator (experimental): `CanFrameRequest::transmitOptions`, `ISimulatedCanController::OnSetTransmitQueueConfiguration`,
  `ISimulatedCanController::OnErrorFrameRequest`, and `ICanEventProducer::Produce` for `CanErrorFrameEvent`,
  `CanErrorCountersChangeEvent`, `CanErrorFrameTransmitEvent` and `CanFrameEventWithChecksums`.

## Added

- Demos: a Docker sample in `Demos/docker` runs the communication demos, except FlexRay, in one simulation with the
  registry, the system controller and each participant in its own container, using Docker Compose. Its image takes
  SIL Kit from a release package or another package, or builds it from the sources, e.g., for arm64. See "Demos in
  Containers" in the documentation. The pull request CI runs it with the package of its Linux build.

## Changed

- **Breaking:** Network Simulator (experimental): `ISimulatedCanController` has the new pure virtual methods
  `OnSetTransmitQueueConfiguration` and `OnErrorFrameRequest`. A simulated CAN controller has to implement them,
  e.g., with an empty body if it does not model a transmit queue or error frames.
- Add Integration Test for Timestamp Behavior
- The documentation now lists every third party dependency found in the source tree with its
  version and license on the Licenses page, followed by the full license text of each component
  that ships one.
- `demos`: the `SilKit-Demos` folder of a release package now contains a `CMakePresets.json` with
  presets for the architecture of the package only (`x64-release`/`x64-debug` or
  `x86-release`/`x86-debug` on Windows, `release`/`debug` on Linux). Visual Studio ("Open Folder")
  and VS Code therefore configure the demos for the architecture of the pre-built SIL Kit, instead
  of possibly choosing a 32-bit build for a 64-bit package.
- CAN: `SilKit_CanTransmitStatus_DefaultMask` now includes `SilKit_CanTransmitStatus_TransmitFailed` and
  `SilKit_CanTransmitStatus_InvalidFrame`, so a frame transmit handler registered with the default mask is also called
  for these statuses. They are only reported by a network simulator, so simulations without one are not affected.
- CAN: `CanTransmitStatus::Canceled` and `BusOff` were marked as not in use; they are now documented as reported by a
  network simulator.
- Network Simulator (experimental, C API): `SilKit_Experimental_NetSim_CanFrameRequest` and
  `SilKit_Experimental_SimulatedCanControllerFunctions` are at struct version 2 (`transmitOptions`,
  `OnSetTransmitQueueConfiguration`, `OnErrorFrameRequest`). Version 1 callers keep working.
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

## Fixed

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
