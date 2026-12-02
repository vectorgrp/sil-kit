# Changelog fragments

Every pull request with a user-visible change adds its changelog entry as a file of its own here,
instead of editing a shared changelog file. Different files never conflict, so PRs don't need
rebasing just because another PR with a changelog entry was merged first.

```
docs/changelog/unreleased/<section>/<short-name>.md
```

`<section>` is one of:

| Folder        | Heading in the changelog                                               |
|---------------|------------------------------------------------------------------------|
| `notes/`      | none: free-form text with its own `## Heading`, put before all sections |
| `added/`      | Added                                                                  |
| `changed/`    | Changed                                                                |
| `deprecated/` | Deprecated                                                             |
| `removed/`    | Removed                                                                |
| `fixed/`      | Fixed                                                                  |

Except in `notes/`, a fragment holds one or more Markdown list items, each starting with `- `.
Continuation lines are indented by two spaces. Fragments are sorted by file name within a section.
`<short-name>` only has to be unique; something like `timesync-blocking-race.md` works well.

Example, `docs/changelog/unreleased/fixed/timesync-blocking-race.md`:

```md
- Fixed a data race on `_blocking` in the time synchronization.
```

When preparing a release, the release manager puts the planned release date into
`docs/changelog/unreleased/RELEASE_DATE` (one line, `YYYY-MM-DD`). The docs and packages built
from then on show that date instead of `UNRELEASED`.

Preview the result with `python3 docs/changelog/assemble.py` (or `--check` to only validate).
The docs build generates `docs/changelog/versions/latest.md` from these files; it is not checked in.
At release, `SilKit/ci/bump_version.py` writes the fragments to `versions/<version>.md` and
deletes them. See `docs/development/release.md`.
