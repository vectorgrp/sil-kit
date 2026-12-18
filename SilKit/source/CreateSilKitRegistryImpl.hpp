// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

// ================================================================================
//  ATTENTION: This header must NOT include any SIL Kit header (neither internal,
//             nor public), as it is used to implement the 'legacy' ABI functions.
// ================================================================================

#include <memory>
#include <string>


// Forward Declarations

namespace SilKit {
namespace Services {
namespace Logging {
struct ILoggerInternal;
} // namespace Logging
} // namespace Services
} // namespace SilKit

namespace SilKit {
namespace Config {
class IParticipantConfiguration;
} // namespace Config
} // namespace SilKit

namespace SilKit {
namespace Vendor {
namespace Vector {
class ISilKitRegistry;
} // namespace Vector
} // namespace Vendor
} // namespace SilKit


// Function Declarations

namespace SilKit {
namespace Vendor {
namespace Vector {

auto CreateSilKitRegistryImpl(std::shared_ptr<SilKit::Config::IParticipantConfiguration> config)
    -> std::unique_ptr<ISilKitRegistry>;

auto GetLoggerInternal(ISilKitRegistry* participant)
    -> SilKit::Services::Logging::ILoggerInternal*; 

//! True if the registry listens on a TCP socket after StartListening. False if it only accepts connections on
//! local domain sockets, e.g., because the TCP port is used by another process.
auto IsListeningOnTcp(ISilKitRegistry* registry) -> bool;
} // namespace Vector
} // namespace Vendor
} // namespace SilKit
