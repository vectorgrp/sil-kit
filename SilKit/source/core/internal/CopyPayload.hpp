// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include <cstring>
#include <utility>

#include "silkit/util/Span.hpp"

#include "core/internal/IPayloadAllocator.hpp"
#include "core/internal/MessageBuffer.hpp"
#include "util/SharedSpan.hpp"

namespace VSilKit {

/*! \brief Copy the data of the user to where it can be sent from without another copy.
 *
 * Small payloads are copied into the message anyway, so they do not use the allocator.
 */
inline auto CopyPayload(IPayloadAllocator& allocator,
                        SilKit::Util::Span<const uint8_t> data) -> SilKit::Util::SharedSpan<uint8_t>
{
    if (data.size() < SilKit::Core::OutOfLinePayloadThreshold)
    {
        return data;
    }

    auto buffer = allocator.Allocate(data.size());
    std::memcpy(buffer.bytes.data(), data.data(), data.size());
    return {std::move(buffer.owner), buffer.bytes};
}

} // namespace VSilKit
