#!/usr/bin/env python3

# SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
#
# SPDX-License-Identifier: MIT

# Assembles the changelog of the unreleased version from the fragments in
# docs/changelog/unreleased/<section>/*.md. Every pull request adds its own
# fragment instead of editing a shared file, so changelog entries never
# conflict. See docs/changelog/unreleased/README.md.
#
# Used by docs/conf.py (writes versions/latest.md for the docs build) and by
# SilKit/ci/bump_version.py (writes versions/<version>.md at release).
#
#   python3 docs/changelog/assemble.py           # print the unreleased changelog
#   python3 docs/changelog/assemble.py --check   # only validate the fragments

import argparse
import pathlib
import re
import sys

CHANGELOG_DIR = pathlib.Path(__file__).resolve().parent
UNRELEASED_DIR = CHANGELOG_DIR / "unreleased"
LATEST = CHANGELOG_DIR / "versions" / "latest.md"
VERSION_HEADER = CHANGELOG_DIR.parents[1] / "SilKit/include/silkit/capi/SilKitVersionMacros.h"

# Directory name -> heading, in the order of Keep a Changelog. "notes" holds
# free-form text (with its own "##" heading) that goes before all sections.
SECTIONS = {
    "notes": None,
    "added": "Added",
    "changed": "Changed",
    "deprecated": "Deprecated",
    "removed": "Removed",
    "fixed": "Fixed",
}
IGNORED = {"README.md", ".gitkeep"}


class FragmentError(Exception):
    pass


def fragments():
    """Returns {section: [(path, text)]}, sorted by file name; raises FragmentError on misplaced or empty files."""
    found = {section: [] for section in SECTIONS}
    errors = []
    for path in sorted(UNRELEASED_DIR.rglob("*")):
        if path.is_dir() or path.name in IGNORED:
            continue
        relative = path.relative_to(UNRELEASED_DIR)
        if len(relative.parts) != 2 or relative.parts[0] not in SECTIONS or path.suffix != ".md":
            errors.append(f"{relative.as_posix()}: expected <section>/<name>.md with <section> one of "
                          f"{', '.join(SECTIONS)}")
            continue
        text = path.read_text(encoding="utf-8").strip()
        if not text:
            errors.append(f"{relative.as_posix()}: empty")
            continue
        if relative.parts[0] != "notes" and not text.startswith("- "):
            errors.append(f"{relative.as_posix()}: must be a list item starting with '- '")
            continue
        found[relative.parts[0]].append((path, text))
    if errors:
        raise FragmentError("invalid changelog fragments:\n  " + "\n  ".join(errors))
    return found


def current_version():
    header = VERSION_HEADER.read_text(encoding="utf-8")
    parts = []
    for component in ("MAJOR", "MINOR", "PATCH"):
        match = re.search(rf"^#define SILKIT_VERSION_{component} (\d+)$", header, re.M)
        if not match:
            raise FragmentError(f"no SILKIT_VERSION_{component} in {VERSION_HEADER}")
        parts.append(match.group(1))
    return ".".join(parts)


def render(version, date="UNRELEASED", found=None):
    """The changelog page of `version` from the fragments, with `date` (YYYY-MM-DD or UNRELEASED)."""
    if found is None:
        found = fragments()
    blocks = [f"# [{version}] - {date}"]
    for section, heading in SECTIONS.items():
        texts = [text for _, text in found[section]]
        if not texts:
            continue
        if heading is None:
            blocks.extend(texts)
        else:
            blocks.append(f"## {heading}\n\n" + "\n".join(texts))
    if len(blocks) == 1:
        blocks.append("> This changelog entry is still empty.")
    return "\n\n".join(blocks) + "\n"


def write_if_changed(path, text):
    """Writes only on change, so that the docs build doesn't see a new file every time."""
    try:
        if path.read_text(encoding="utf-8") == text:
            return
    except FileNotFoundError:
        pass
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def write_latest():
    write_if_changed(LATEST, render(current_version()))


def main():
    parser = argparse.ArgumentParser(description="Assemble the unreleased changelog from its fragments.")
    parser.add_argument("--check", action="store_true", help="only validate the fragments")
    args = parser.parse_args()
    try:
        text = render(current_version())
    except FragmentError as e:
        sys.exit(f"error: {e}")
    if not args.check:
        sys.stdout.write(text)


if __name__ == "__main__":
    main()
