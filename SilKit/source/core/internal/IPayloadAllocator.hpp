// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

#include "silkit/util/Span.hpp"

namespace VSilKit {

//! \brief Writable memory for one payload, which stays valid for as long as the owner is referenced.
struct PayloadBuffer
{
    std::shared_ptr<const void> owner;
    SilKit::Util::Span<uint8_t> bytes;
};

//! \brief Provides the memory of payloads that are sent without copying them.
class IPayloadAllocator
{
public:
    virtual ~IPayloadAllocator() = default;

    //! \brief Allocate uninitialized memory. Thread-safe. The memory may outlive the allocator.
    virtual auto Allocate(size_t size) -> PayloadBuffer = 0;
};

class HeapPayloadAllocator final : public IPayloadAllocator
{
public:
    auto Allocate(size_t size) -> PayloadBuffer override
    {
        // NB: not make_shared, which would initialize the bytes.
        std::shared_ptr<uint8_t[]> memory{new uint8_t[size]};
        const SilKit::Util::Span<uint8_t> bytes{memory.get(), size};
        return {std::move(memory), bytes};
    }
};

} // namespace VSilKit
