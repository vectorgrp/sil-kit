#!/usr/bin/env python3

# SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
#
# SPDX-License-Identifier: MIT

# Assembles the changelog from the fragments in
# docs/changelog/unreleased/<section>/*.md. Every pull request adds its own
# fragment instead of editing a shared file, so changelog entries never
# conflict. See docs/changelog/unreleased/README.md.
#
# Lifecycle of a version's changelog:
#   1. During development, the fragments are rendered as versions/latest.md,
#      "# [<version>] - UNRELEASED", by the docs build (docs/conf.py).
#   2. When preparing the delivery, SilKit/ci/finalize_changelog.py writes them
#      to versions/<version>.md with the release date and deletes them.
#      Fragments merged after that belong to the next version and show up as
#      "# [Unreleased]" until the version bump.
#   3. SilKit/ci/bump_version.py bumps the version; it needs step 2 done.
#
# The docs build also generates the version list of overview.rst, so neither
# script edits it.
#
#   python3 docs/changelog/assemble.py           # print the unreleased changelog
#   python3 docs/changelog/assemble.py --check   # only validate the fragments
#   python3 docs/changelog/assemble.py -o FILE   # write it to FILE

import argparse
import pathlib
import re
import sys

CHANGELOG_DIR = pathlib.Path(__file__).resolve().parent
UNRELEASED_DIR = CHANGELOG_DIR / "unreleased"
VERSIONS_DIR = CHANGELOG_DIR / "versions"
LATEST = VERSIONS_DIR / "latest.md"
TOCTREE = CHANGELOG_DIR / "versions-toctree.inc"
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


def fragment_paths(found):
    return [path for entries in found.values() for path, _ in entries]


def current_version():
    header = VERSION_HEADER.read_text(encoding="utf-8")
    parts = []
    for component in ("MAJOR", "MINOR", "PATCH"):
        match = re.search(rf"^#define SILKIT_VERSION_{component} (\d+)$", header, re.M)
        if not match:
            raise FragmentError(f"no SILKIT_VERSION_{component} in {VERSION_HEADER}")
        parts.append(match.group(1))
    return ".".join(parts)


def version_page(version):
    return VERSIONS_DIR / f"{version}.md"


def render(heading, found):
    """A changelog page with the heading `heading` (without "# ") from the fragments in `found`."""
    blocks = [f"# {heading}"]
    for section, title in SECTIONS.items():
        texts = [text for _, text in found[section]]
        if not texts:
            continue
        if title is None:
            blocks.extend(texts)
        else:
            blocks.append(f"## {title}\n\n" + "\n".join(texts))
    if len(blocks) == 1:
        blocks.append("> This changelog entry is still empty.")
    return "\n\n".join(blocks) + "\n"


def render_latest(found=None):
    """The page of the fragments: "[<version>] - UNRELEASED", or "[Unreleased]" once <version>.md is finalized."""
    if found is None:
        found = fragments()
    version = current_version()
    if version_page(version).exists():
        return render("[Unreleased]", found)
    return render(f"[{version}] - UNRELEASED", found)


def latest_is_listed(found):
    """latest.md is left out of the docs between finalizing a version and the next fragment, when it is empty."""
    return not version_page(current_version()).exists() or bool(fragment_paths(found))


def version_pages():
    """The pages in versions/, newest first: x.y.z.md by version, then the older <major>.rst pages."""
    semver = []
    older = []
    for path in VERSIONS_DIR.iterdir():
        match = re.fullmatch(r"(\d+)\.(\d+)\.(\d+)\.md", path.name)
        if match:
            semver.append((tuple(int(x) for x in match.groups()), path.name))
        elif path.suffix == ".rst":
            match = re.match(r"\d+", path.name)
            older.append((int(match.group()) if match else -1, path.name))
    return [name for _, name in sorted(semver, reverse=True)] + [name for _, name in sorted(older, reverse=True)]


def render_toctree(include_latest):
    entries = (["latest.md"] if include_latest else []) + version_pages()
    lines = [".. toctree::", "   :maxdepth: 1", ""] + [f"   versions/{name}" for name in entries]
    return "\n".join(lines) + "\n"


def write_if_changed(path, text):
    """Writes only on change, so that the docs build doesn't see a new file every time."""
    try:
        if path.read_text(encoding="utf-8") == text:
            return
    except FileNotFoundError:
        pass
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def write_docs_sources():
    """Called by docs/conf.py: writes latest.md and the version list. Returns whether latest.md is listed."""
    found = fragments()
    listed = latest_is_listed(found)
    write_if_changed(LATEST, render_latest(found))
    write_if_changed(TOCTREE, render_toctree(listed))
    return listed


def main():
    parser = argparse.ArgumentParser(description="Assemble the unreleased changelog from its fragments.")
    parser.add_argument("--check", action="store_true", help="only validate the fragments")
    parser.add_argument("-o", "--output", type=pathlib.Path, help="write to this file instead of stdout")
    args = parser.parse_args()
    try:
        text = render_latest()
    except FragmentError as e:
        sys.exit(f"error: {e}")
    if args.check:
        return
    if args.output:
        write_if_changed(args.output, text)
    else:
        sys.stdout.write(text)


if __name__ == "__main__":
    main()
