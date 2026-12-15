# [5.0.9] - UNRELEASED

## Added

- Demos: a Docker sample in `Demos/docker` runs the communication demos, except FlexRay, in one simulation with the
  registry, the system controller and each participant in its own container, using Docker Compose. Its image takes
  SIL Kit from a release package or another package, or builds it from the sources, e.g., for arm64. See "Demos in
  Containers" in the documentation. The pull request CI runs it with the package of its Linux build.

## Changed

- Add Integration Test for Timestamp Behavior
- The documentation now lists every third party dependency found in the source tree with its
  version and license on the Licenses page, followed by the full license text of each component
  that ships one.
- `demos`: the `SilKit-Demos` folder of a release package now contains a `CMakePresets.json` with
  presets for the architecture of the package only (`x64-release`/`x64-debug` or
  `x86-release`/`x86-debug` on Windows, `release`/`debug` on Linux). Visual Studio ("Open Folder")
  and VS Code therefore configure the demos for the architecture of the pre-built SIL Kit, instead
  of possibly choosing a 32-bit build for a 64-bit package.
- `SilKitVersionMacros.h` is now committed to the source tree instead of being generated at CMake configure time.
  It is the single source of truth for the version numbers; `SilKitVersion.cmake` reads them from it.
  `SilKit/ci/bump_version.py` bumps the version and rotates the changelog. See `docs/development/release.md`.
- The build number, git hash and pre-release suffix are build-time settings (`cmake -DSILKIT_BUILD_NUMBER=N`,
  `-DSILKIT_BUILD_GIT_HASH=<hash>`, `-DSILKIT_VERSION_SUFFIX=rc1`). The git hash defaults to `git rev-parse HEAD`.
  The installed `SilKitVersionMacros.h` only carries fallbacks for these three; query them at runtime via
  `SilKit::Version` or the C API instead.
- Switching between `SetSimulationStepHandler` and `SetSimulationStepHandlerAsync` is now rejected once
  `StartLifecycle()` has been called (`SilKit::StateError`, `SilKit_ReturnCode_WRONGSTATE` in the C API). Setting
  another handler of the same kind at runtime, e.g., to change the step size, remains possible.

## Fixed

- LIN: `SendDynamicResponse` now throws a `SilKit::StateError`, as documented, if the controller was not initialized using `InitDynamic`. Previously, the call was silently processed.
- LIN: Calling a master-only method on a slave, or a method that is not available after `InitDynamic`, now throws a
  `SilKit::StateError` (`SilKit_ReturnCode_WRONGSTATE` in the C API), as documented. Previously, a plain
  `SilKit::SilKitError` was thrown (`SilKit_ReturnCode_UNSPECIFIEDERROR`).
