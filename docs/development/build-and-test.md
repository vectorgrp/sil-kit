# Building and Testing SIL Kit

For people changing SIL Kit itself. Prerequisites, CMake options, selecting tests by label, coverage and
packaging are in [Getting Started as a SIL Kit Developer](build.rst).

## Build and test

```sh
git submodule update --init --recursive
cmake --preset debug && cmake --build --preset debug && ctest --preset debug --output-on-failure
ctest --preset debug -R Test_CanSerdes --output-on-failure    # single suite
```

- The presets set `SILKIT_WARNINGS_AS_ERRORS=ON`, except the QNX cross presets; a bare `cmake ..` is more
  permissive than CI.
- Sanitizers have no CMake option: pass `-DCMAKE_CXX_FLAGS=-fsanitize=...` on the `relwithdebinfo` preset, as
  CI does.
- Sources are explicit lists in the nearest `add_library(O_... OBJECT ...)`, all linked into the one `SilKit`
  shared library. Public headers are globbed, so a new one needs a re-configure.

## Merge gates

A pull request to `main` or to a `dev/**` or `dev_**` branch must pass:

- **DCO**: `Signed-off-by:` from the author, and from the committer when they differ, checked by
  `SilKit/ci/check_dco_signed.py`. `fixup` commits are exempt.
- **License headers**: `SilKit/ci/check_licenses.sh`, which scans `.c* .h* .py CMakeLists.txt .sh`.

The clang-format and clang-tidy jobs only report; they do not block a merge. clang-format versions disagree, so
format only the lines you write (see [C++ Style](style.md)).

The lifetime-safety job also only reports: it builds with Clang 23 and `-Wlifetime-safety-permissive` and lists
the warnings in its job summary. They point at a pointer, reference or view that outlives its object.

## Tests

**CTest registers one entry per test source file and runs `--gtest_filter=<file stem>.*`. A suite named
differently from its file runs zero cases and reports PASS.** Pass `TESTSUITE_NAME` to
`add_silkit_test_to_executable` (`SilKit/cmake/SilKitTest.cmake`) when they must differ.

| Files | Label | Rules |
|---|---|---|
| `Test_*.cpp` | `unit` | Beside the code they test, independent of the public API. Exception: `IntegrationTests/Hourglass/Test_Hourglass*.cpp` tests the hourglass against a mocked C-API. |
| `ITest_*.cpp` | `integration` | Use only the network simulator and the public `SilKit` library; `ITest_Internals_*` may use internals. They start their own in-process registry. |
| `FTest_*.cpp` | `functional` | Functional and performance tests. CI runs `-L 'unit\|integration'` and skips them; run them locally. |

The label belongs to the test executable, not to the file: a new executable passes it to
`add_silkit_test_executable(<name> LABEL <label>)`, and configuring fails without one.

Some integration tests are built on `Demos/`, so a demo change can break them.
