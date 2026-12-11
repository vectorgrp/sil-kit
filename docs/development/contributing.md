# Definition of Done and Reviewing

For people changing SIL Kit itself.

## Definition of done

- **Tests first**: `Test_*`, plus `ITest_*` for features; backward-compatibility coverage when the wire protocol
  or the configuration changes. See [Building and Testing SIL Kit](build-and-test.md).
- **Docs for every user-visible surface**:

  | Surface | Where |
  |---|---|
  | Public API | Doxygen in the public header (Doxygen reads only `SilKit/include/silkit`), plus the `docs/api/**` page and its C-API mirror |
  | Configuration | `docs/configuration/*-configuration.rst`; a new root node also needs the outline, the Overview table and the toctree in `configuration.rst` |
  | Command line of a utility | `docs/utilities/utilities.rst` and `docs/man/` |

  A new `.rst` file joins a toctree or is marked `:orphan:`.
- **Docs build**: CI builds the docs with warnings as errors when a pull request touches `docs/**` or
  `SilKit/include/silkit/**`, so a page still referring to a renamed public symbol fails there. The code samples
  under `docs/code-samples/` are not compiled; build the one that has a target, `sample_silkit_new_config`,
  yourself when an API it uses changes.
- **Changelog** for user-visible changes only: `docs/changelog/versions/latest.md` under `## Added`, `## Fixed`
  or `## Changed`, written for a user.
- The applicable **merge gates** pass with warnings as errors, and the branch is reviewed as a pull request.

## Adding a participant-configuration option

Every item is required. The `schemaPaths_v1` one is the one that gets missed.

1. The field and `operator==` in `ParticipantConfiguration.{hpp,cpp}`
2. `YamlReader.cpp` and `YamlWriter.cpp`
3. `ParticipantConfiguration.schema.json`
4. The hardcoded `schemaPaths_v1` in `SilKit/source/config/YamlValidator.cpp`; without it, valid configurations
   are rejected at load
5. The fixtures `ParticipantConfiguration_Full.{json,yaml}`
6. The suites `Test_ParticipantConfiguration`, `Test_YamlParser` and `Test_YamlValidator`

Then run `python3 SilKit/ci/validate_participant_configs.py`; CI runs it only after the merge.

## Git

DCO is checked on pull requests (see the merge gates in [Building and Testing SIL Kit](build-and-test.md)).
Leave the history of a feature branch unrewritten: a missing `Signed-off-by:` gets a warning, not a rebase.

## Reviewing

A review is done when the security, C++ and user perspectives each have findings citing `file:line`, or
"nothing to add". Branches that change only docs, CI or tooling get only the user perspective.

- **Security**: peers send attacker-controlled bytes. `serdes` readers bounds-check and survive truncated frames,
  lengths supplied by the network are capped before allocating, queues stay bounded, and default listen addresses
  get no wider.
- **C++**: the lifetime of registered handlers relative to their controller, and everything in
  [C++ Style](style.md) and [Stability Guarantees](stability.md).
- **User**: old configurations and older peers keep working, the defaults work with no configuration, and the
  changelog is written for a user.
