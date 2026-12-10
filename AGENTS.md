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

## Rules for agents

- Ask before opening pull requests, committing, or creating branches. Never rewrite history to add DCO trailers.
- **Format only the lines you write**; the CI format check only reports, and clang-format versions disagree.
- **Experiment mode** replaces the definition of done once the user asks for a PoC, reproducer or quick hack —
  never infer it. Take the shortest path to the finding: no tests, docs or changelog; hardcoding is fine. Keep
  C++17 without undefined behaviour, existing tests and the public API working, and the experiment off `main`.
  A slow path, race or wrong value is as good a reproducer as a failing test.
