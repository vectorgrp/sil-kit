#!/usr/bin/env python3

# SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
#
# SPDX-License-Identifier: MIT

# Bumps the SIL Kit version: patches SilKitVersionMacros.h, assembles the
# changelog fragments in docs/changelog/unreleased/ into
# docs/changelog/versions/<current-version>.md, deletes the fragments and lists
# the new page in docs/changelog/overview.rst.
# See docs/development/release.md.

import argparse
import datetime
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "docs/changelog"))
import assemble  # noqa: E402

HEADER = ROOT / "SilKit/include/silkit/capi/SilKitVersionMacros.h"
VERSIONS_DIR = ROOT / "docs/changelog/versions"
OVERVIEW = ROOT / "docs/changelog/overview.rst"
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
    parser = argparse.ArgumentParser(description="Bump the SIL Kit version and rotate the changelog.")
    parser.add_argument("version", help="new version, e.g. 5.0.9")
    parser.add_argument("--date", type=datetime.date.fromisoformat,
                        help="release date of the current version, YYYY-MM-DD (default: the date in "
                             "docs/changelog/unreleased/RELEASE_DATE, or today if there is none)")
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

    current_name = ".".join(map(str, current))

    archive = VERSIONS_DIR / (current_name + ".md")
    if archive.exists():
        die(f"{archive.relative_to(ROOT)} already exists")

    try:
        fragments = assemble.fragments()
    except assemble.FragmentError as e:
        die(str(e))
    fragment_paths = [path for found in fragments.values() for path, _ in found]
    if not fragment_paths:
        die(f"no changelog fragments in {assemble.UNRELEASED_DIR.relative_to(ROOT)}")
    try:
        planned = assemble.release_date()
    except assemble.FragmentError as e:
        die(str(e))
    if planned != "UNRELEASED":
        fragment_paths.append(assemble.RELEASE_DATE)
    date = args.date or (planned if planned != "UNRELEASED" else datetime.date.today())
    changelog = assemble.render(current_name, date, fragments)

    overview, overview_eol = read(OVERVIEW)
    anchor = re.search(r"^( *)versions/latest\.md$", overview, re.M)
    if not anchor:
        die(f"no 'versions/latest.md' entry in {OVERVIEW.relative_to(ROOT)}")
    overview = f"{overview[:anchor.end()]}\n{anchor.group(1)}versions/{current_name}.md{overview[anchor.end():]}"

    for component, value in zip(COMPONENTS, new):
        header = re.sub(rf"^(#define SILKIT_VERSION_{component} )\d+$", rf"\g<1>{value}", header, flags=re.M)

    write(HEADER, header, header_eol, args.dry_run)
    write(archive, changelog, overview_eol, args.dry_run)
    write(OVERVIEW, overview, overview_eol, args.dry_run)
    for path in fragment_paths:
        print(f"{'[dry-run] ' if args.dry_run else ''}delete {path.relative_to(ROOT)}")
        if not args.dry_run:
            path.unlink()


if __name__ == "__main__":
    main()
