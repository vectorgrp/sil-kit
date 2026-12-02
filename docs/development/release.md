---
orphan: true
---

# !!! Version Bumps and the Changelog

For maintainers.

## Where the version lives

`SilKit/include/silkit/capi/SilKitVersionMacros.h` holds `SILKIT_VERSION_MAJOR`,
`_MINOR` and `_PATCH`. It is the single source of truth: `SilKit/cmake/SilKitVersion.cmake`
reads the numbers from it, and the library and the utilities' Windows resources include it.

## The changelog

Each PR adds its changelog entry as a file of its own under
`docs/changelog/unreleased/<section>/`, see `docs/changelog/unreleased/README.md`. Nobody edits a
shared changelog file, so changelog entries don't cause merge conflicts between PRs.
`docs/changelog/versions/latest.md` is generated from the fragments by the docs build
(`docs/conf.py`) and is not checked in. So is the version list of `docs/changelog/overview.rst`.
Preview the unreleased changelog with:

```sh
python3 docs/changelog/assemble.py
```

## Finalize the changelog (start of a delivery)

```sh
python3 SilKit/ci/finalize_changelog.py --dry-run --date 2026-12-15
python3 SilKit/ci/finalize_changelog.py --date 2026-12-15
```

This writes the fragments to `docs/changelog/versions/<current-version>.md` with the release date
(default: today) and deletes them. Polish the wording and order in that file, commit as
`changelog: finalize X.Y.Z`, and merge it to main before the delivery build, so the build's docs
and packages carry the final changelog. Fragments merged afterwards belong to the next version;
the docs list them as `[Unreleased]` until the version bump.

## Bump the version (end of a delivery)

```sh
python3 SilKit/ci/bump_version.py --dry-run 5.0.10
python3 SilKit/ci/bump_version.py 5.0.10
```

This sets the version in the header. It refuses to run before the changelog of the current
version is finalized. Review with `git diff`, commit as `version: bump to X.Y.Z`, and open a PR to
merge the commit to main.

## Build identity

The git hash, build number and pre-release suffix describe a *build*. The header only
carries fallbacks, CMake supplies the real values:

```sh
cmake -B <build-dir> -DSILKIT_BUILD_GIT_HASH=<hash> -DSILKIT_BUILD_NUMBER=42 -DSILKIT_VERSION_SUFFIX=rc1
```

- `SILKIT_BUILD_GIT_HASH` defaults to `git rev-parse HEAD`, evaluated at configure time.
  Without git it falls back to `UNKNOWN`.
- `SILKIT_BUILD_NUMBER` defaults to `0` and also fills the Windows `FILEVERSION`.
- `SILKIT_VERSION_SUFFIX` marks a pre-release. It changes `SilKit::Version::String()`
  to `5.0.8-rc1` and the CPack archive names.

## See also

- {doc}`build` for build configuration and packaging
- `docs/for-developers/versioning.md` for what the version numbers promise
