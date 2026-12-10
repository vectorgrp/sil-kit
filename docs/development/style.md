# C++ Style

For people changing SIL Kit itself.

## Files and formatting

- New files start with the SPDX header, before `#pragma once`. The year is fixed at creation, and the holder is
  whoever holds the copyright on your work, named as in the top-level `LICENSE`:

  ```cpp
  // SPDX-FileCopyrightText: <year> <copyright holder>
  //
  // SPDX-License-Identifier: MIT
  ```

- **Format only the lines you write.** clang-format versions disagree, so leave surrounding code as it is.
- Quotes for project headers: `"silkit/..."` for public ones, and for internal ones the path below
  `SilKit/source/`, such as `"core/vasio/ConnectPeer.hpp"`, never the bare filename. The path avoids clashes
  between files of the same name and shows where a header comes from. Keep the existing include order.
- `ThirdParty/` is vendored and not edited: change SIL Kit's integration code instead, and document any
  exception.

## Naming

| Kind | Style |
|---|---|
| Member fields | `_member` |
| Locals, parameters, public struct fields | camelCase |
| Methods, types, namespaces, enumerators | PascalCase |
| Globals, constants | no prefix |

Public doxygen comments use `/*!` with `\brief` and `\param`, and `//!<` for fields.

## Design

- C++17.
- Composition and static dispatch over inheritance and virtuals; smart pointers for ownership; interfaces only
  where testing or dependency injection needs them.
- Comments only where the code cannot speak.
- Header-only code: declarations first, definitions in a block after them.

## Adding a bus type

Follow CAN and LIN: public datatypes → C-API → wire messages → `IMsgFor*` → SimBehavior (trivial and detailed)
→ controller → serdes.

- Register wire types in `SilKit/source/core/internal/traits/SilKitMsgTraits.hpp`, unless the API types can be
  sent directly.
- Register controller keys in `SilKit/source/core/internal/ServiceConfigKeys.hpp`.

## Migrations in progress

Apply these to new and touched code only:

- Internal namespaces move to `VSilKit`. Done in `services/metrics`, `core/vasio/io`, `config` and `dashboard`.
  The public API keeps `SilKit::*`.
- Trailing return types: `auto f() -> T`.
