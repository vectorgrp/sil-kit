#!/usr/bin/env python3

# SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
#
# SPDX-License-Identifier: MIT

# Finalizes the changelog of the current version when preparing a delivery:
# writes the fragments in docs/changelog/unreleased/ to
# docs/changelog/versions/<current-version>.md with the release date and
# deletes them. The version bump (bump_version.py) comes later.
# See docs/development/release.md.

import argparse
import datetime
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "docs/changelog"))
import assemble  # noqa: E402


def die(message):
    sys.exit("error: " + message)


def main():
    parser = argparse.ArgumentParser(description="Write the changelog fragments to the page of the current version.")
    parser.add_argument("--date", type=datetime.date.fromisoformat, default=datetime.date.today(),
                        help="release date, YYYY-MM-DD (default: today)")
    parser.add_argument("-n", "--dry-run", action="store_true", help="only print what would be done")
    args = parser.parse_args()
    prefix = "[dry-run] " if args.dry_run else ""

    try:
        version = assemble.current_version()
        found = assemble.fragments()
    except assemble.FragmentError as e:
        die(str(e))

    page = assemble.version_page(version)
    if page.exists():
        die(f"{page.relative_to(ROOT)} already exists; bump the version first (bump_version.py)")
    paths = assemble.fragment_paths(found)
    if not paths:
        die(f"no changelog fragments in {assemble.UNRELEASED_DIR.relative_to(ROOT)}")

    print(f"{prefix}write {page.relative_to(ROOT)}")
    if not args.dry_run:
        with open(page, "w", encoding="utf-8", newline="\n") as f:
            f.write(assemble.render(f"[{version}] - {args.date}", found))
    for path in paths:
        print(f"{prefix}delete {path.relative_to(ROOT)}")
        if not args.dry_run:
            path.unlink()


if __name__ == "__main__":
    main()
