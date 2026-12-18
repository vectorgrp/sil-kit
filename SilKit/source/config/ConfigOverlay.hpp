// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include <string>
#include <vector>

#include "config/ParticipantConfiguration.hpp"

namespace SilKit {
namespace Config {

//! Merges a configuration overlay into a copy of the participant configuration.
//!
//! The overlay is a JSON object in the schema of the participant configuration. It may be partial.
//!   - Objects are merged key by key.
//!   - A `null` member deletes the key. Nulls inside subtrees that are copied into the configuration are dropped.
//!   - A non-empty list of a section that is merged by name is merged by name: an entry with a known name changes that
//!     entry, an entry with a new name is appended. These sections are the CAN, LIN, Ethernet and FlexRay controllers,
//!     the data publishers and subscribers, the RPC clients and servers, and the trace sinks and sources. The reader
//!     requires a "Name" for each entry of them.
//!   - An entry of such a list that holds only its name and `"$patch": "delete"` removes the configured entry of that
//!     name. Entries apply in order, so a later entry with the same name adds it again.
//!   - All other values replace the configured value, including every other list (also the metrics sinks, where the
//!     name is optional) and the empty list.
//!
//! The overlay and the merged document must be valid in the participant configuration schema. Unknown keys are errors
//! here, where the configuration reader only warns about them. This includes unknown keys with a `null` value.
//! `$patch` is the one key that is not part of the schema. It is checked separately.
//!
//! `warnings` receives a message for each entry that the overlay deletes but the configuration does not have. The
//! caller logs them, because the participant's logger may not exist yet.
//!
//! \throws SilKit::ConfigurationError if the overlay is not a JSON object, is invalid, uses `$patch` anywhere but in an
//!         entry of a named list, or yields an invalid document.
auto ApplyConfigOverlay(const ParticipantConfiguration& base, const std::string& overlayJson,
                        std::vector<std::string>& warnings) -> ParticipantConfiguration;

} // namespace Config
} // namespace SilKit
