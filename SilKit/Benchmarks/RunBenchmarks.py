#! /usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
#
# SPDX-License-Identifier: MIT

"""Runs the end-to-end benchmarks and compares builds of the SIL Kit.

Each participant is a process of its own. Repetitions of all builds are interleaved, so that a drift of
the machine affects all of them alike. See README.md for details.

    RunBenchmarks.py run --build base=_build/base/Release --build new=_build/release/Release -o results.json
    RunBenchmarks.py compare results.json base new
"""

import argparse
import dataclasses
import json
import os
import platform
import random
import shutil
import socket
import statistics
import subprocess
import sys
import tempfile
import time

EXE_SUFFIX = ".exe" if platform.system() == "Windows" else ""
KIB = 1024
MIB = 1024 * 1024

TRANSPORTS = {
    "tcp": {"Middleware": {"EnableDomainSockets": False}},
    "local": {"Middleware": {"EnableDomainSockets": True}},
}

# Build options. Shared memory is negotiated on top of the transport of the case.
SHARED_MEMORY = {
    "shm": {"Enabled": True},
    "shm-spin": {"Enabled": True, "SpinMicroseconds": 100},
}


@dataclasses.dataclass(frozen=True)
class Build:
    """A build of the library, and how to use it. Variants of one build are compared like different builds."""
    directory: str
    shared_memory: dict | None = None

    @classmethod
    def parse(cls, text: str) -> "Build":
        directory, *options = text.split(",")
        if len(options) > 1 or not set(options) <= SHARED_MEMORY.keys():
            sys.exit(f"expected at most one build option of {', '.join(SHARED_MEMORY)} instead of '{','.join(options)}'")
        return cls(os.path.abspath(directory), SHARED_MEMORY[options[0]] if options else None)

    def configuration(self, transport: str) -> dict:
        middleware = dict(TRANSPORTS[transport]["Middleware"])
        if self.shared_memory:
            middleware["SharedMemory"] = self.shared_memory
        return {"Middleware": middleware}


@dataclasses.dataclass(frozen=True)
class Case:
    scenario: str
    size: int
    service: str = "pubsub"
    participants: int = 2
    transport: str = "local"
    rate: float = 0.0
    messages_per_step: int = 10
    touch: bool = True

    @property
    def name(self) -> str:
        parts = [self.scenario, self.service, self.transport, f"{self.size}B", f"{self.participants}p"]
        if self.rate:
            parts.append(f"{self.rate:g}Hz")
        if self.scenario == "steps":
            parts.append(f"{self.messages_per_step}m")
        if not self.touch:
            parts.append("notouch")
        return "/".join(parts)


def short_suite() -> list[Case]:
    cases = [Case("pingpong", size) for size in (16, KIB, 64 * KIB, MIB)]
    cases += [Case("stream", size) for size in (16, KIB, 64 * KIB, MIB)]
    cases += [Case("stream", 100_000, touch=False)]
    cases += [Case("stream", size, participants=9) for size in (16, 64 * KIB)]
    cases += [Case("stream", 64 * KIB, rate=1000)]
    cases += [Case("steps", 16, participants=4, messages_per_step=50),
              Case("steps", 64 * KIB, participants=4, messages_per_step=4)]
    cases += [Case("pingpong", 64 * KIB, service="rpc"),
              Case("pingpong", 1500, service="ethernet"),
              Case("pingpong", 64, service="can")]
    return cases


def full_suite() -> list[Case]:
    sizes = (16, 128, KIB, 64 * KIB, MIB, 16 * MIB)
    cases = []
    for transport in TRANSPORTS:
        for size in sizes:
            cases.append(Case("pingpong", size, transport=transport))
            cases += [Case("stream", size, participants=receivers + 1, transport=transport) for receivers in (1, 2, 8)]
        cases += [Case("stream", size, rate=1000, transport=transport) for size in (16, KIB, 64 * KIB)]
        cases += [Case("steps", size, participants=participants, messages_per_step=count, transport=transport)
                  for size, count in ((16, 50), (64 * KIB, 4)) for participants in (2, 4, 8)]
        cases += [Case("pingpong", size, service="rpc", transport=transport) for size in (16, KIB, 64 * KIB, MIB)]
        cases += [Case("pingpong", 1500, service="ethernet", transport=transport),
                  Case("pingpong", 64, service="can", transport=transport)]
    return cases


SUITES = {"short": short_suite, "full": full_suite}


def free_port() -> int:
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        return probe.getsockname()[1]


def wait_for_port(port: int, process: subprocess.Popen):
    for _ in range(200):
        if process.poll() is not None:
            raise RuntimeError(f"the registry exited with {process.returncode}")
        try:
            socket.create_connection(("127.0.0.1", port), timeout=0.2).close()
            return
        except OSError:
            time.sleep(0.05)
    raise RuntimeError("the registry did not start")


def run_case(case: Case, build: Build, executable: str, seconds: float) -> dict:
    """Runs all participants of a case. Returns the merged metrics."""
    environment = dict(os.environ)
    # the executable is shared by all builds, the library is not
    for variable in ("PATH", "LD_LIBRARY_PATH", "DYLD_LIBRARY_PATH"):
        environment[variable] = build.directory + os.pathsep + environment.get(variable, "")

    port = free_port()
    uri = f"silkit://127.0.0.1:{port}"
    with tempfile.TemporaryDirectory() as directory:
        registry_log = open(os.path.join(directory, "registry.log"), "wb")
        registry = subprocess.Popen([os.path.join(build.directory, "sil-kit-registry" + EXE_SUFFIX), "-u", uri],
                                    stdout=registry_log, stderr=subprocess.STDOUT, cwd=directory, env=environment)
        processes = []
        try:
            wait_for_port(port, registry)
            for index in range(case.participants):
                output = os.path.join(directory, f"{index}.json")
                command = [executable, "--scenario", case.scenario, "--service", case.service,
                           "--registry-uri", uri, "--configuration", json.dumps(build.configuration(case.transport)),
                           "--output", output, "--index", str(index), "--participants", str(case.participants),
                           "--size", str(case.size), "--seconds", str(seconds), "--rate", str(case.rate),
                           "--messages-per-step", str(case.messages_per_step)]
                if not case.touch:
                    command.append("--no-touch")
                processes.append((subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                                                   cwd=directory, env=environment), output))
            errors = []
            for index, (process, _) in enumerate(processes):
                _, stderr = process.communicate(timeout=seconds + 90)
                if process.returncode != 0:
                    errors.append(f"participant {index} exited with {process.returncode}: "
                                  + stderr.decode(errors="replace").strip()[-500:])
            if errors:
                raise RuntimeError("; ".join(errors))

            results = []
            for _, output in processes:
                with open(output, encoding="utf-8") as file:
                    results.append(json.load(file))
            return merge(case, results)
        finally:
            for process, _ in processes:
                if process.poll() is None:
                    process.kill()
                    process.wait()
            registry.kill()
            registry.wait()
            registry_log.close()


def merge(case: Case, results: list[dict]) -> dict:
    driver, *peers = results
    if case.scenario == "steps":
        # everyone does the same, so the mean over all participants describes the case
        peers = results
        merged = {key: value for key, value in driver.items() if key != "index"}
        merged["received_mib_per_s"] = sum(p["received_mib_per_s"] for p in results)
    else:
        merged = {key: value for key, value in driver.items() if key != "index"}
        merged["sender_cpu_us_per_message"] = merged.pop("cpu_us_per_message")
        if case.rate:
            del merged["sender_cpu_us_per_message"]  # the pacing loop spins
            del merged["cpu_load"]

    if case.scenario == "stream":
        merged["receiver_cpu_us_per_message"] = statistics.mean(p["cpu_us_per_message"] for p in peers)
        for key in peers[0]:
            if key.startswith("latency_") and key.endswith("_us"):
                merged[key] = statistics.median(p[key] for p in peers)
        merged["receiver_peak_memory_mib"] = max(p["peak_memory_mib"] for p in peers)
    elif case.scenario == "steps":
        merged["cpu_us_per_message"] = statistics.mean(p["cpu_us_per_message"] for p in peers)
        merged["peak_memory_mib"] = max(p["peak_memory_mib"] for p in peers)
    return merged


def cpu_name() -> str:
    if platform.system() == "Linux":
        with open("/proc/cpuinfo", encoding="utf-8") as file:
            for line in file:
                if line.startswith("model name"):
                    return line.split(":", 1)[1].strip()
    return platform.processor()


def command_run(args) -> int:
    builds = {}
    for build in args.build:
        name, separator, path = build.partition("=")
        if not separator:
            sys.exit(f"expected NAME=DIRECTORY instead of '{build}'")
        builds[name] = Build.parse(path)
    executable = os.path.abspath(args.executable or os.path.join(
        list(builds.values())[-1].directory, "SilKitEndToEndBenchmark" + EXE_SUFFIX))

    cases = [case for case in SUITES[args.suite]() if all(part in case.name for part in args.filter)]
    if args.list:
        print("\n".join(case.name for case in cases))
        return 0

    # NB: Windows loads libraries next to the executable first, so it must not run from a build directory.
    isolated = tempfile.TemporaryDirectory()
    executable = shutil.copy2(executable, isolated.name)

    samples = {case.name: {name: [] for name in builds} for case in cases}
    failures = []
    for repetition in range(args.repetitions):
        for case in cases:
            order = list(builds.items())
            if repetition % 2:
                order.reverse()
            for name, build in order:
                print(f"[{repetition + 1}/{args.repetitions}] {case.name} ({name})", flush=True)
                try:
                    samples[case.name][name].append(run_case(case, build, executable, args.seconds))
                except (RuntimeError, subprocess.TimeoutExpired) as error:
                    failures.append({"case": case.name, "build": name, "error": str(error)})
                    print(f"  FAILED: {error}", flush=True)

    isolated.cleanup()

    document = {
        "machine": {"cpu": cpu_name(), "cores": os.cpu_count(), "os": platform.platform()},
        "time": time.strftime("%Y-%m-%dT%H:%M:%S"),
        "seconds": args.seconds,
        "builds": {name: dataclasses.asdict(build) for name, build in builds.items()},
        "samples": samples,
        "failures": failures,
    }
    with open(args.output, "w", encoding="utf-8") as file:
        json.dump(document, file, indent=1)
    print(f"wrote {args.output}, {len(failures)} failed runs")
    return 1 if failures else 0


LOWER_IS_BETTER = ("_us", "_us_per_message", "_mib", "cpu_load")
HEADLINES = {
    "pingpong": ("roundtrip_p50_us", "roundtrip_p99_us", "sender_cpu_us_per_message"),
    "stream": ("throughput_mib_per_s", "messages_per_s", "sender_cpu_us_per_message", "receiver_cpu_us_per_message"),
    "steps": ("steps_per_s", "cpu_us_per_message"),
}


def headlines(case_name: str) -> tuple:
    if "Hz/" in case_name + "/":
        return ("latency_p50_us", "latency_p99_us", "receiver_cpu_us_per_message")
    return HEADLINES[case_name.split("/")[0]]


def ratio_interval(base: list[float], new: list[float], generator: random.Random) -> tuple:
    """Bootstrapped 95% confidence interval for the ratio of the medians."""
    ratios = sorted(statistics.median(generator.choices(new, k=len(new)))
                    / statistics.median(generator.choices(base, k=len(base))) for _ in range(2000))
    return ratios[int(0.025 * len(ratios))], ratios[int(0.975 * len(ratios))]


def print_rows(rows: list[tuple]):
    widths = [max(len(row[i]) for row in rows) for i in range(len(rows[0]))]
    for row in rows:
        print("  ".join(cell.ljust(width) if i < 2 else cell.rjust(width)
                        for i, (cell, width) in enumerate(zip(row, widths))).rstrip())


def command_compare(args) -> int:
    with open(args.results, encoding="utf-8") as file:
        document = json.load(file)
    generator = random.Random(0)
    rows = [("case", "metric", args.base, args.new, "ratio", "95% interval", "verdict")]
    for case_name, builds in document["samples"].items():
        base, new = builds.get(args.base, []), builds.get(args.new, [])
        if not base or not new:
            rows.append((case_name, "-", "-", "-", "-", "-", "no data"))
            continue
        for metric in (sorted(base[0]) if args.all else headlines(case_name)):
            base_values = [sample[metric] for sample in base]
            new_values = [sample[metric] for sample in new]
            if not all(base_values) or not all(new_values):
                continue
            base_median, new_median = statistics.median(base_values), statistics.median(new_values)
            low, high = ratio_interval(base_values, new_values, generator)
            is_noise = low <= 1.0 + args.threshold and high >= 1.0 - args.threshold
            improved = (high < 1.0) == metric.endswith(LOWER_IS_BETTER)
            rows.append((case_name, metric, f"{base_median:.4g}", f"{new_median:.4g}",
                         f"{new_median / base_median:.2f}", f"{low:.2f}..{high:.2f}",
                         "no change" if is_noise else "better" if improved else "WORSE"))
    print_rows(rows)
    for failure in document["failures"]:
        print(f"FAILED {failure['case']} ({failure['build']}): {failure['error']}")
    return 0


def command_show(args) -> int:
    with open(args.results, encoding="utf-8") as file:
        document = json.load(file)
    rows = [("case", "metric", "build", "median", "min", "max", "runs")]
    for case_name, builds in document["samples"].items():
        for build, samples in builds.items():
            for metric in (sorted(samples[0]) if args.all and samples else headlines(case_name)):
                values = [sample[metric] for sample in samples]
                if values:
                    rows.append((case_name, metric, build, f"{statistics.median(values):.4g}", f"{min(values):.4g}",
                                 f"{max(values):.4g}", str(len(values))))
    print_rows(rows)
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)

    run = commands.add_parser("run", help="measure one or more builds")
    run.add_argument("--build", action="append", required=True, metavar="NAME=DIRECTORY[,OPTION]",
                     help="directory with the SIL Kit library and registry to measure, can be repeated")
    run.add_argument("--executable", help="benchmark executable, default: the one of the last build")
    run.add_argument("--suite", choices=SUITES, default="short")
    run.add_argument("--filter", action="append", default=[], help="run only cases containing this text")
    run.add_argument("--repetitions", type=int, default=10)
    run.add_argument("--seconds", type=float, default=2.0, help="measured time per run")
    run.add_argument("--list", action="store_true", help="print the selected cases and exit")
    run.add_argument("-o", "--output", default="results.json")
    run.set_defaults(function=command_run)

    compare = commands.add_parser("compare", help="compare two builds of one result file")
    compare.add_argument("results")
    compare.add_argument("base")
    compare.add_argument("new")
    compare.add_argument("--threshold", type=float, default=0.03, help="relative change that is still 'no change'")
    compare.add_argument("--all", action="store_true", help="all metrics instead of the headlines")
    compare.set_defaults(function=command_compare)

    show = commands.add_parser("show", help="print the medians of a result file")
    show.add_argument("results")
    show.add_argument("--all", action="store_true", help="all metrics instead of the headlines")
    show.set_defaults(function=command_show)

    args = parser.parse_args()
    return args.function(args)


if __name__ == "__main__":
    sys.exit(main())
