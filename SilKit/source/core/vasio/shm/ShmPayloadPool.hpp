// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "silkit/util/Span.hpp"

#include "core/internal/IPayloadAllocator.hpp"
#include "core/internal/MessageBuffer.hpp"

namespace VSilKit {

//! \brief Keeps payloads of a pool on behalf of another process, that has possibly returned them in the meantime.
class IShmPayloadHolder
{
public:
    virtual ~IShmPayloadHolder() = default;

    //! \brief Release the payloads that the other process has returned. Called on any thread, must not throw.
    virtual void ReleaseReturnedPayloads() = 0;
};

struct ShmPayloadLocation
{
    uint32_t segmentId;
    uint64_t offset;
};

struct ShmSegmentInfo
{
    uint32_t id;
    std::string name;
    uint64_t size;
};

/*! \brief Allocates payloads in shared memory, that other processes can read but not modify.
 *
 * All functions are thread-safe. The bookkeeping is in private memory: other processes cannot damage it.
 *
 * Payloads stay valid after the pool has been destroyed. If there is no shared memory left, payloads are allocated on
 * the heap instead, which is slower but always works.
 */
class ShmPayloadPool final : public IPayloadAllocator
{
public:
    //! \param maximumSize Limits the size of all segments, in bytes.
    explicit ShmPayloadPool(size_t maximumSize);
    ~ShmPayloadPool() override;

    //! Smaller payloads are allocated on the heap. They are copied into the message anyway.
    static constexpr size_t MinimumSharedSize{SilKit::Core::OutOfLinePayloadThreshold};

    auto Allocate(size_t size) -> PayloadBuffer override;

    //! \brief Allocate shared memory for a payload of any size, or return nothing if there is none left.
    auto TryAllocate(size_t size) -> std::optional<PayloadBuffer>;

    //! \brief Tell where in shared memory the bytes are. Nothing is returned for memory that is not from this pool.
    auto Locate(SilKit::Util::Span<const uint8_t> bytes) const -> std::optional<ShmPayloadLocation>;

    //! \brief The segments that are currently used for new payloads.
    auto Segments() const -> std::vector<ShmSegmentInfo>;

    //! \brief Changes whenever Segments changes.
    auto Version() const -> uint64_t;

    /*! \brief Never use the segment for a new payload again.
     *
     * Required if a process has left without returning its payloads. It might still read them.
     */
    void Retire(uint32_t segmentId);

    //! \brief The holder is asked to release payloads, before more memory is allocated.
    void AddHolder(std::weak_ptr<IShmPayloadHolder> holder);

    //! \brief The size of all segments, including the retired ones that contain payloads, in bytes.
    auto MappedSize() const -> size_t;

    //! \brief The number of payloads that were allocated on the heap, because there was no shared memory left.
    auto HeapFallbackCount() const -> uint64_t;

private:
    struct Segment;
    struct State;

    std::shared_ptr<State> _state;
    HeapPayloadAllocator _heap;
};

} // namespace VSilKit
