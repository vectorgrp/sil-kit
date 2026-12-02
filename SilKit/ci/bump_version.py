#!/usr/bin/env python3

# SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
#
# SPDX-License-Identifier: MIT

# Bumps the SIL Kit version in SilKitVersionMacros.h. The changelog of the
# current version must be finalized first (finalize_changelog.py writes
# docs/changelog/versions/<current-version>.md).
# See docs/development/release.md.

import argparse
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "docs/changelog"))
import assemble  # noqa: E402

HEADER = ROOT / "SilKit/include/silkit/capi/SilKitVersionMacros.h"
COMPONENTS = ("MAJOR", "MINOR", "PATCH")


def die(message):
    sys.exit("error: " + message)


def read(path):
    # Reading in text mode turns every line ending into "\n". f.newlines records which ones the
    # file really used: None if it has no line break, a string for one kind, a tuple if mixed.
    with open(path, encoding="utf-8") as f:
        text = f.read()
        newlines = f.newlines

    if newlines is None:
        newlines = ()
    elif isinstance(newlines, str):
        newlines = (newlines,)

    if "\r\n" in newlines:
        eol = "\r\n"
    else:
        eol = "\n"
    return text, eol


def write(path, text, eol, dry_run):
    print(f"{'[dry-run] ' if dry_run else ''}write {path.relative_to(ROOT)}")
    if not dry_run:
        with open(path, "w", encoding="utf-8", newline=eol) as f:
            f.write(text)


def main():
    parser = argparse.ArgumentParser(description="Bump the SIL Kit version.")
    parser.add_argument("version", help="new version, e.g. 5.0.9")
    parser.add_argument("-n", "--dry-run", action="store_true", help="only print the files that would be written")
    args = parser.parse_args()

    match = re.fullmatch(r"(\d+)\.(\d+)\.(\d+)", args.version)
    if not match:
        die("version must be MAJOR.MINOR.PATCH")
    new = tuple(int(x) for x in match.groups())

    header, header_eol = read(HEADER)
    current = []
    for component in COMPONENTS:
        match = re.search(rf"^#define SILKIT_VERSION_{component} (\d+)$", header, re.M)
        if not match:
            die(f"no SILKIT_VERSION_{component} in {HEADER.relative_to(ROOT)}")
        current.append(int(match.group(1)))
    current = tuple(current)
    if new <= current:
        die(f"{args.version} is not newer than {'.'.join(map(str, current))}")

    page = assemble.version_page(".".join(map(str, current)))
    if not page.exists():
        die(f"{page.relative_to(ROOT)} does not exist; finalize the changelog first (finalize_changelog.py)")

    for component, value in zip(COMPONENTS, new):
        header = re.sub(rf"^(#define SILKIT_VERSION_{component} )\d+$", rf"\g<1>{value}", header, flags=re.M)

    write(HEADER, header, header_eol, args.dry_run)


if __name__ == "__main__":
    main()
