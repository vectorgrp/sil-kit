<!--
SPDX-FileCopyrightText: 2026 Vector Informatik GmbH

SPDX-License-Identifier: MIT
-->

# SIL Kit Benchmarks

End-to-end benchmarks for people changing SIL Kit itself. They are not installed and not part of the CI tests.
`Demos/tools/Benchmark` remains the tool for users, and for comparing releases.

- Every participant is a process of its own.
- The sender writes and the receiver reads and verifies every payload byte, except in the `notouch` cases.
- Only the public API is used, so one executable measures different builds of the library.

## Build

```sh
cmake --preset release -DSILKIT_BUILD_BENCHMARKS=ON
cmake --build --preset release
```

## Run and compare

Keep the library and registry of the base revision in a directory of their own, then measure both builds together.
Their repetitions are interleaved, so a drift of the machine affects both.

```sh
python SilKit/Benchmarks/RunBenchmarks.py run --build base=_build/baseline --build new=_build/release/Release -o results.json
python SilKit/Benchmarks/RunBenchmarks.py compare results.json base new
```

- `--suite full` runs all sizes, transports and receiver counts, and takes long. `--filter`, `--seconds` and
  `--repetitions` shorten a run; `--list` prints the cases.
- Append `,shm` or `,shm-spin` to the directory of a build to measure it with shared memory, without and with
  spinning, e.g. `--build shm=_build/release/Release,shm`.
- Do not use the machine otherwise. Compile before measuring, not meanwhile.
- `compare` prints the ratio of the medians with a bootstrapped 95% interval. Changes within the interval or the
  threshold are reported as `no change`. Compare a build with a copy of itself to see the noise of a machine.

## Cases

| Scenario | Description | Headline metrics |
|---|---|---|
| `pingpong` | One message at a time between two participants, over PubSub, RPC, Ethernet or CAN | round trip percentiles, CPU time |
| `stream` | One sender, one or more receivers. As fast as a window of unacknowledged messages allows, or at a fixed rate | throughput, CPU time per message; latency percentiles at a fixed rate |
| `steps` | Synchronized simulation, everyone sends to everyone in each step | steps per second, CPU time per message |

Notes on the metrics:

- `throughput_mib_per_s` is the sum over all receivers.
- The latency of a stream without a rate is mostly the time spent in queues, so it is not a headline metric.
- With a rate, the sender spins to keep the pace, so its CPU time is not reported.
- Windows accounts CPU time in coarse ticks. Use at least `--seconds 0.5`.
