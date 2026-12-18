// SPDX-License-Identifier: MIT

#pragma once

#include <map>
#include <string>

#include "core/vasio/VAsioDatatypes.hpp"

namespace SilKit {
namespace Core {

//! Placeholder until the registry loads overrides from a document: one overlay per participant name.
//!
//! The overlay of a participant is a partial participant configuration in JSON, as it is sent in a
//! ConfigOverrideReply. A participant without an entry gets no override.
using ConfigOverrides = std::map<std::string, std::string>;

//! Parses a JSON object that maps a participant name to its overlay, for example
//!
//!   { "ECU_FL": { "CanControllers": [ { "Name": "CAN1", "Network": "CAN_Front" } ] },
//!     "ECU_FR": { "Logging": { "Sinks": [ { "Type": "Stdout", "Level": "Debug" } ] } } }
//!
//! Each overlay is kept as JSON text and is checked when the participant applies it, not here. Throws a
//! ConfigurationError if the text is not JSON, is not an object, or if an overlay is not an object.
auto ParseConfigOverrides(const std::string& json) -> ConfigOverrides;

//! Reads the file at the path and forwards its text to ParseConfigOverrides. Throws a ConfigurationError if the file
//! cannot be opened, or for the reasons of ParseConfigOverrides, naming the path.
auto LoadConfigOverrides(const std::string& path) -> ConfigOverrides;

//! The reply for a request: Success with the overlay of the requesting participant, or Success with an empty overlay
//! (no override) if there is none. The registry fills in the message header.
auto MakeConfigOverrideReply(const ConfigOverrides& overrides, const ConfigOverrideRequest& request)
    -> ConfigOverrideReply;

} // namespace Core
} // namespace SilKit
