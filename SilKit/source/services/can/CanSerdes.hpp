// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include "core/internal/MessageBuffer.hpp"
#include "wire/can/WireCanMessages.hpp"

#include "silkit/services/can/CanDatatypes.hpp"

namespace SilKit {
namespace Services {
namespace Can {

void Serialize(SilKit::Core::MessageBuffer& buffer, const Services::Can::WireCanFrameEvent& msg);
void Serialize(SilKit::Core::MessageBuffer& buffer, const Services::Can::CanFrameTransmitEvent& msg);
void Serialize(SilKit::Core::MessageBuffer& buffer, const Services::Can::CanControllerStatus& msg);
void Serialize(SilKit::Core::MessageBuffer& buffer, const Services::Can::CanConfigureBaudrate& msg);
void Serialize(SilKit::Core::MessageBuffer& buffer, const Services::Can::CanSetControllerMode& msg);
void Serialize(SilKit::Core::MessageBuffer& buffer, const Services::Can::WireCanErrorFrameEvent& msg);
void Serialize(SilKit::Core::MessageBuffer& buffer, const Services::Can::WireCanErrorFrameRequest& msg);

void Deserialize(SilKit::Core::MessageBuffer& buffer, Services::Can::WireCanFrameEvent& out);
void Deserialize(SilKit::Core::MessageBuffer& buffer, Services::Can::CanFrameTransmitEvent& out);
void Deserialize(SilKit::Core::MessageBuffer& buffer, Services::Can::CanControllerStatus& out);
void Deserialize(SilKit::Core::MessageBuffer& buffer, Services::Can::CanConfigureBaudrate& out);
void Deserialize(SilKit::Core::MessageBuffer& buffer, Services::Can::CanSetControllerMode& out);
void Deserialize(SilKit::Core::MessageBuffer& buffer, Services::Can::WireCanErrorFrameEvent& out);
void Deserialize(SilKit::Core::MessageBuffer& buffer, Services::Can::WireCanErrorFrameRequest& out);

} // namespace Can
} // namespace Services
} // namespace SilKit

// WireCanErrorCountersChangeEvent, WireCanErrorFrameTransmitEvent and CanConfigureTransmitQueue are aliases of the
// experimental types: their serdes functions are in the types' namespace to be found by argument-dependent lookup.
namespace SilKit {
namespace Experimental {
namespace Services {
namespace Can {

void Serialize(SilKit::Core::MessageBuffer& buffer, const CanErrorCountersChangeEvent& msg);
void Serialize(SilKit::Core::MessageBuffer& buffer, const CanErrorFrameTransmitEvent& msg);
void Serialize(SilKit::Core::MessageBuffer& buffer, const CanTransmitQueueConfiguration& msg);

void Deserialize(SilKit::Core::MessageBuffer& buffer, CanErrorCountersChangeEvent& out);
void Deserialize(SilKit::Core::MessageBuffer& buffer, CanErrorFrameTransmitEvent& out);
void Deserialize(SilKit::Core::MessageBuffer& buffer, CanTransmitQueueConfiguration& out);

} // namespace Can
} // namespace Services
} // namespace Experimental
} // namespace SilKit
