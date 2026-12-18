// SPDX-License-Identifier: MIT

#pragma once

#include <map>
#include <string>
#include <utility>

#include "core/vasio/VAsioDatatypes.hpp"

namespace SilKit {
namespace Core {

//! (participantName, simulationName)
using ConfigOverrideKey = std::pair<std::string, std::string>;

//! One overlay per participant and simulation. The overlay is a partial participant configuration in JSON, as it is
//! sent in a ConfigOverrideReply. A participant without an entry gets no override.
using ConfigOverrides = std::map<ConfigOverrideKey, std::string>;

//! Parses a JSON object that maps a simulation name to an object that maps a participant name to its overlay, for
//! example
//!
//!   { "Simulation1": {
//!       "ECU_FL": { "CanControllers": [ { "Name": "CAN1", "Network": "CAN_Front" } ] },
//!       "ECU_FR": { "Logging": { "Sinks": [ { "Type": "Stdout", "Level": "Debug" } ] } } },
//!     "Simulation2": {
//!       "ECU_FL": { "Middleware": { "ConnectAttempts": 3 } } } }
//!
//! The default simulation (a registry URI without path) is named "".
//!
//! Each overlay is kept as JSON text and is checked when the participant applies it, not here. Throws a
//! ConfigurationError if the text is not JSON, or if the root, a simulation or an overlay is not an object.
auto ParseConfigOverrides(const std::string& json) -> ConfigOverrides;

//! Reads the file at the path and forwards its text to ParseConfigOverrides. Throws a ConfigurationError if the file
//! cannot be opened, or for the reasons of ParseConfigOverrides, naming the path.
auto LoadConfigOverrides(const std::string& path) -> ConfigOverrides;

//! The reply for a request: Success with the overlay of the requesting participant in the requested simulation, or
//! Success with an empty overlay (no override) if there is none. The registry fills in the message header.
auto MakeConfigOverrideReply(const ConfigOverrides& overrides, const ConfigOverrideRequest& request)
    -> ConfigOverrideReply;

} // namespace Core
} // namespace SilKit
