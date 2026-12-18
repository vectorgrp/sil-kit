#!/usr/bin/env python3

# SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
#
# SPDX-License-Identifier: MIT

"""
Print a Markdown summary of the Clang lifetime-safety warnings (-Wlifetime-safety*) in a build log.

A warning in a header repeats once per translation unit, so each (file, line, column, group) counts once.
Warnings in third-party code are counted, but not listed.
"""

from collections import Counter

import argparse
import re
import sys

WARNING_PATTERN = re.compile(r"^(\S+?):(\d+):(\d+): warning: (.*) \[(-Wlifetime-safety[^\]]*)\]$")
THIRD_PARTY_MARKERS = ("/ThirdParty/", "/_deps/", "/usr/")


def read_unique_warnings(log_path: str, source_root: str):
    unique_warnings = {}
    with open(log_path, "r", encoding="utf-8", errors="replace") as log:
        for log_line in log:
            match = WARNING_PATTERN.match(log_line.rstrip())
            if not match:
                continue
            path, line_number, column, message, group = match.groups()
            if source_root and path.startswith(source_root):
                path = path[len(source_root):]
            unique_warnings[(path, int(line_number), int(column), group)] = message
    return unique_warnings


def is_third_party(path: str) -> bool:
    return any(marker in "/" + path for marker in THIRD_PARTY_MARKERS)


def print_summary(own_warnings, third_party_count: int):
    print("### Clang lifetime safety\n")
    print(f"{len(own_warnings)} warnings in SIL Kit code, {third_party_count} in third-party code.\n")
    if not own_warnings:
        return

    counts_by_group = Counter(group for (_path, _line_number, _column, group) in own_warnings)
    print("| Warning group | Count |")
    print("|---|---:|")
    for group, count in counts_by_group.most_common():
        print(f"| `{group}` | {count} |")
    print()

    print("| Location | Group | Message |")
    print("|---|---|---|")
    for (path, line_number, _column, group), message in sorted(own_warnings.items()):
        table_safe_message = message.replace("|", "\\|")
        print(f"| `{path}:{line_number}` | `{group}` | {table_safe_message} |")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build_log", help="output of a build with -Wlifetime-safety* flags")
    parser.add_argument("--source-root", default="", help="prefix to strip from the reported paths")
    parser.add_argument("--fail-on-warnings", action="store_true",
                        help="exit with status 1 if SIL Kit code has warnings")
    args = parser.parse_args()

    source_root = args.source_root.rstrip("/") + "/" if args.source_root else ""
    unique_warnings = read_unique_warnings(args.build_log, source_root)

    own_warnings = {}
    third_party_count = 0
    for key, message in unique_warnings.items():
        if is_third_party(key[0]):
            third_party_count += 1
        else:
            own_warnings[key] = message

    print_summary(own_warnings, third_party_count)

    if args.fail_on_warnings and own_warnings:
        sys.exit(1)


if __name__ == "__main__":
    main()
