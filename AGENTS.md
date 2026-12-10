# SIL Kit (FOSS) — Agent Instructions

This file covers changes to SIL Kit itself. **Writing a program against SIL Kit** instead: link `SilKit::SilKit`
via `find_package(SilKit REQUIRED CONFIG)`, start from `docs/code-samples/simple/` and
`docs/for-developers/developers.rst`, and skip the rest of this file.

## Where to look

| Task | Read |
|---|---|
| Build, run tests, merge gates, which test kind goes where | `docs/development/build-and-test.md` |
| CMake options, prerequisites, tests by label, coverage, packaging, docs build | `docs/development/build.rst` |
| What must stay compatible: public API, ABI, wire format | `docs/development/stability.md` |
| Naming, formatting, headers, adding a bus type | `docs/development/style.md` |
| Definition of done, adding a configuration option, reviewing | `docs/development/contributing.md` |
| Writing `.rst` docs | `docs/development/rst-help.rst` |
| Versioning policy | `docs/for-developers/versioning.md` |
| Version bumps, rotating the changelog | `docs/development/release.md` |
